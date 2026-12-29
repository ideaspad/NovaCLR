#ifndef NOVACLR_VM_TYPED_DATA_STORE_H
#define NOVACLR_VM_TYPED_DATA_STORE_H

#include "vm/typed/data_container.h"
#include "vm/typed/builder.h"
#include "vm/typed/nfloat.h"
#include "vm/typed/arithmetic.h"
#include "vm/typed/numbers.h"
#include "vm/typed/strings.h"

#include <algorithm>
#include <array>
#include <deque>
#include <map>
#include <string>

namespace novaclr::vm::typed::relational {

// Invocation-local handles, never storage pointers. Membership is kept in the
// owning collection; a removed column/row/table can still have active locals.
// Values are StringPool identifiers. A missing cell is database null, distinct
// from an empty string. The supported typed columns box on object reads.
class Store final {
    using Id = uint32_t;
    using Cells = std::map<Id, Id>;
    using Args = std::array<Number, 4>;
    static constexpr Id detached = 1, unchanged = 2, added = 4, deleted = 8, modified = 16;
    static constexpr Id original = 256, current = 512, proposed = 1024, default_version = 1536;

    struct Record {
        Tag kind = None;
        Id parent = 0;
        Id name = 0, space = 0, prefix = 0;
        Kind field_type = Kind::String;
        Id initial = 0, generation = 0;
        bool initialized = true, enforce = true, sensitive = false, explicit_case = false;
        Id tables = 0, columns = 0, rows = 0, relations = 0, children = 0, parents = 0;
        Id left = 0, right = 0;
        Id capacity = 50, length = UINT32_MAX, mapping = 1, caption = 0;
        bool read_only = false, nullable = true, unique = false;
        uint64_t seed = 0, step = 1;
        std::vector<Id> items;
        Id state = detached, error = 0;
        bool editing = false;
        Cells values, saved, pending, errors;
        Id default_view = 0, manager = 0, new_row = 0, row = 0;
        Id filter = 22, next_column = 1, ordinal_suffix = 0;
        bool allow_edit = true, allow_delete = true, allow_new = true;
        bool default_sort = false, deferred = false, locked = false;
        Cells view_rows;
    };

    std::deque<Record> records_;
    size_t budget_ = 2000000;

    void spend(size_t cost) {
        if (cost > budget_) throw StorageError{7, "data container work limit"};
        budget_ -= cost;
    }
    [[noreturn]] static void unsupported() {
        throw StorageError{5, "unsupported data container operation"};
    }
    [[noreturn]] static void argument() { throw StorageError{6, "System.ArgumentException"}; }
    [[noreturn]] static void invalid() { throw StorageError{6, "System.InvalidOperationException"}; }
    [[noreturn]] static void missing() { throw StorageError{6, "System.IndexOutOfRangeException"}; }

    Record& get(Id id) {
        if (!id) throw StorageError{6, "System.NullReferenceException"};
        if (id > records_.size()) throw StorageError{3, "invalid data container handle"};
        return records_[id - 1];
    }
    Id create(Tag kind, Id parent = 0) {
        if (records_.size() >= 1024) throw StorageError{7, "data container handle limit"};
        records_.emplace_back();
        const Id id = static_cast<Id>(records_.size());
        auto& r = records_.back();
        r.kind = kind;
        r.parent = parent;
        if (kind == Set) {
            r.tables = create(Tables, id);
            r.relations = create(Relations, id);
        } else if (kind == Table) {
            r.columns = create(Columns, id);
            r.rows = create(Rows, id);
            r.children = create(Relations, id);
            r.parents = create(Relations, id);
        } else if (kind == Row) {
            r.editing = true;
            initialize_row(r);
        }
        return id;
    }

    static Id arg(const Args& args, size_t index = 0) { return static_cast<Id>(args[index].bits); }
    static Id cell(const Cells& values, Id column) {
        const auto it = values.find(column);
        return it == values.end() ? 0 : it->second;
    }
    static std::u16string_view text(StringPool& strings, Id id) {
        return id ? std::u16string_view(strings.text(id)) : std::u16string_view{};
    }
    static Id nonnull(StringPool& strings, Id id) { return id ? id : strings.create(u""); }

    bool equals(StringPool& strings, Id a, Id b, bool fold) {
        if (a == b) return true;
        const auto x = text(strings, a), y = text(strings, b);
        spend(x.size() + y.size() + 1);
        return fold ? compare_char_text(x, y, true) == 0 : x == y;
    }
    Id space(const Record& r) {
        if (r.space || !r.parent || (r.kind != Column && r.kind != Table)) return r.space;
        return space(get(r.parent));
    }
    bool sensitive(const Record& r) {
        return r.kind == Table && r.parent && !r.explicit_case ? get(r.parent).sensitive : r.sensitive;
    }
    static Id at(const Record& group, Id index) {
        if (index >= group.items.size()) missing();
        return group.items[index];
    }
    static Id index_of(const Record& group, Id item) {
        const auto it = std::find(group.items.begin(), group.items.end(), item);
        return it == group.items.end() ? UINT32_MAX : static_cast<Id>(it - group.items.begin());
    }
    Id lookup(StringPool& strings, const Record& group, Id name, bool qualified = false, Id ns = 0) {
        if (!name) return 0;
        Id exact = 0, folded = 0;
        for (const auto id : group.items) {
            auto& item = get(id);
            if (qualified && !equals(strings, space(item), ns, false)) continue;
            if (equals(strings, item.name, name, false)) exact = exact ? UINT32_MAX : id;
            else if (equals(strings, item.name, name, true)) folded = folded ? UINT32_MAX : id;
        }
        const Id found = exact ? exact : folded;
        if (found == UINT32_MAX) argument();
        return found;
    }
    Id generated(StringPool& strings, Record& group) {
        const auto* prefix = group.kind == Tables ? u"Table" : group.kind == Columns ? u"Column" : u"Relation";
        const Id first = group.kind == Columns ? group.next_column : 1;
        for (Id i = first; i <= first + group.items.size(); ++i) {
            std::u16string name(prefix);
            for (char n : std::to_string(i)) name.push_back(static_cast<char16_t>(n));
            const Id id = strings.create(name);
            if (!lookup(strings, group, id)) {
                if (group.kind == Columns) group.next_column = i + 1;
                return id;
            }
        }
        invalid();
    }
    void unique_name(StringPool& strings, const Record& group, Id id, Id name, Id ns) {
        for (const Id other : group.items) {
            if (other == id) continue;
            auto& existing = get(other);
            if (!equals(strings, name, existing.name, group.kind == Relations)) continue;
            if (group.kind != Tables || equals(strings, ns, space(existing), false))
                throw StorageError{6, "System.Data.DuplicateNameException"};
        }
    }
    void rename(StringPool& strings, Id id, Id name) {
        auto& r = get(id);
        if (text(strings, name).empty() && (r.kind == Set || r.parent)) argument();
        if (r.parent) {
            auto& owner = get(r.parent);
            unique_name(strings, get(r.kind == Table ? owner.tables : r.kind == Column ?
                        owner.columns : owner.relations), id, name, space(r));
        }
        if (r.kind == Column && r.parent && !equals(strings, r.name, name, false)) ++get(r.parent).generation;
        r.name = name;
        r.ordinal_suffix = 0;
    }

    static bool version(const Record& row, Id which) {
        if (which == current) return row.state != detached && row.state != deleted;
        if (which == original) return row.state != detached && row.state != added;
        if (which == proposed) return row.editing;
        if (which == default_version) return row.editing || version(row, current);
        argument();
    }
    static const Cells& values(const Record& row, Id which) {
        if (!version(row, which)) throw StorageError{6, "System.Data.VersionNotFoundException"};
        if (which == original) return row.saved;
        if (which == proposed || (which == default_version && row.editing)) return row.pending;
        return row.values;
    }
    void validate(StringPool& strings, Id id, const Cells& data) {
        auto& table = get(get(id).parent);
        if (table.parent && !get(table.parent).enforce) return;
        for (auto column : get(table.columns).items) {
            spend(1);
            auto& c = get(column);
            Id value = cell(data, column);
            if (!value && !c.nullable) throw StorageError{6, "System.Data.NoNullAllowedException"};
            if (text(strings, value).size() > c.length) argument();
            if (!c.unique) continue;
            for (auto other : get(table.rows).items) {
                spend(1);
                if (other == id || !version(get(other), current)) continue;
                const auto b = cell(get(other).values, column);
                if ((!b && !value) || (value && b && equals(strings, value, b, !sensitive(table))))
                    throw StorageError{6, "System.Data.ConstraintException"};
            }
        }
    }
    void validate_table(StringPool& strings, Id table) {
        for (auto row : get(get(table).rows).items) {
            if (version(get(row), current)) validate(strings, row, get(row).values);
        }
    }
    static void erase(Record& group, Id id) {
        const auto pos = std::find(group.items.begin(), group.items.end(), id);
        if (pos == group.items.end()) argument();
        group.items.erase(pos);
    }
    void detach(Id id, bool clearing = false) {
        auto& row = get(id);
        if (row.state != detached) {
            auto& rows = get(get(row.parent).rows);
            rows_changed(row.parent, index_of(rows, id), true, clearing);
            erase(rows, id);
        }
        row.state = detached;
        row.editing = false;
        row.saved.clear();
        row.pending.clear();
        row.values.clear();
    }
    void end_edit(StringPool& strings, Id id) {
        auto& row = get(id);
        if (!row.editing || row.state == detached) return;
        validate(strings, id, row.pending);
        row.values.swap(row.pending);
        row.pending.clear();
        row.editing = false;
        if (row.state == unchanged) row.state = modified;
    }
    void change(StringPool& strings, Id id, Op op) {
        auto& row = get(id);
        spend(1 + row.values.size() + row.saved.size());
        if (op == Op::BeginEdit) {
            if (row.state == deleted) throw StorageError{6, "System.Data.DeletedRowInaccessibleException"};
            if (!row.editing) row.pending = row.values;
            row.editing = true;
        } else if (op == Op::EndEdit) end_edit(strings, id);
        else if (op == Op::Cancel) {
            row.editing = false;
            row.pending.clear();
        } else if (op == Op::SetAdded || op == Op::SetModified) {
            if (row.state != unchanged) invalid();
            row.state = op == Op::SetAdded ? added : modified;
            if (row.state == added) row.saved.clear();
        } else if (op == Op::Accept) {
            end_edit(strings, id);
            if (row.state == deleted) detach(id);
            else if (row.state == detached) throw StorageError{6, "System.Data.RowNotInTableException"};
            else {
                row.saved = row.values;
                row.state = unchanged;
            }
        } else if (op == Op::Delete) {
            if (row.state == added) detach(id);
            else if (row.state != detached) {
                row.editing = false;
                row.pending.clear();
                row.values.clear();
                row.state = deleted;
            }
        } else if (op == Op::Reject) {
            row.editing = false;
            row.pending.clear();
            if (row.state == added) detach(id);
            else if (row.state != detached) {
                validate(strings, id, row.saved);
                row.values = row.saved;
                row.state = unchanged;
            }
        } else unsupported();
    }

    void update(StringPool& strings, Id table, Op op) {
        const auto ids = get(get(table).rows).items;
        for (auto row : ids) {
            if (op == Op::Clear) detach(row, true);
            else change(strings, row, op);
        }
    }
    bool errors(const Record& r) {
        if (r.kind == Row) return r.error || !r.errors.empty();
        for (auto child : get(r.kind == Table ? r.rows : r.tables).items) {
            spend(1);
            if (errors(get(child))) return true;
        }
        return false;
    }
    Id column_id(StringPool& strings, const Record& row, Number key) {
        auto& columns = get(get(row.parent).columns);
        const Id x = static_cast<Id>(key.bits);
        if (key.kind == Kind::I32) return at(columns, x);
        const Id id = key.kind == Kind::String ? lookup(strings, columns, x) : x;
        if (!id || get(id).kind != Column || get(id).parent != row.parent) argument();
        return id;
    }
    uint64_t row_value(StringPool& strings, Id id, const Call& call, const Args& args) {
        auto& row = get(id);
        const auto op = static_cast<Op>(call.id);
        const auto column = column_id(strings, row, args[0]);
        const Id value = arg(args, 1);
        const bool setter = call.signature.result.kind == Kind::Void;
        if (op == Op::ColumnError) {
            if (!setter) return nonnull(strings, cell(row.errors, column));
            if (text(strings, value).empty()) row.errors.erase(column);
            else row.errors[column] = value;
            return 0;
        }
        if (!setter) {
            const auto which = call.signature.parameters.size() == 2 ? value : default_version;
            const auto result = cell(values(row, which), column);
            if (op == Op::IsNull) return !result;
            return result;
        }
        if (value && args[1].kind != Kind::String) unsupported();
        if (get(column).read_only && row.state != detached)
            throw StorageError{6, "System.Data.ReadOnlyException"};
        const bool begin = !row.editing;
        if (begin) change(strings, id, Op::BeginEdit);
        if (!value) row.pending.erase(column);
        else row.pending[column] = value;
        if (begin) {
            try { end_edit(strings, id); }
            catch (...) { row.editing = false; row.pending.clear(); throw; }
        }
        return 0;
    }
    Id get_parent(StringPool& strings, const Record& row, const Call& call, const Args& args) {
        const auto& group = get(get(row.parent).parents);
        const auto key = call.signature.parameters.front().kind == Kind::String ?
                         lookup(strings, group, arg(args)) : arg(args);
        if (!key) return 0;
        const auto& link = get(key);
        if (link.kind != Relation || get(link.right).parent != row.parent || !link.parent) argument();
        const auto which = call.signature.parameters.size() == 2 ? arg(args, 1) : default_version;
        const auto value = cell(values(row, which), link.right);
        if (!value) return 0;
        auto& table = get(get(link.left).parent);
        Id result = 0;
        for (auto id : get(table.rows).items) {
            spend(1);
            const auto& candidate = get(id);
            const auto source = which == original ? original : current;
            if (!version(candidate, source)) continue;
            const auto other = cell(values(candidate, source), link.left);
            if (!other || !equals(strings, value, other, !sensitive(table))) continue;
            if (result) throw StorageError{6, "System.Data.DataException"};
            result = id;
        }
        return result;
    }

    Id construct(StringPool& strings, Tag tag, const Args& args) {
        const Id id = create(tag);
        auto& r = get(id);
        r.name = arg(args);
        if (tag == Column && args[1].kind == Kind::RuntimeType) {
            r.field_type = column_kind(arg(args, 1));
            if (!text(strings, arg(args, 2)).empty()) unsupported();
            if (args[3].kind == Kind::I32 && arg(args, 3)) {
                const auto mapping = arg(args, 3);
                if (mapping == 3) unsupported();
                if (mapping > 4) throw StorageError{6, "System.ArgumentOutOfRangeException"};
                r.mapping = mapping;
            }
        }
        if (tag == Set && text(strings, r.name).empty()) r.name = strings.create(u"NewDataSet");
        if (tag == Table) r.space = arg(args, 1);
        if (tag == Relation) {
            if (arg(args, 3)) unsupported(); // no implicit constraint creation
            r.left = arg(args, 1);
            r.right = arg(args, 2);
            if (!r.left || !r.right || r.left == r.right) argument();
            const auto a = get(r.left).parent, b = get(r.right).parent;
            if (!a || !b || !get(a).parent || get(a).parent != get(b).parent) argument();
        }
        return id;
    }
    void add(StringPool& strings, Record& group, Id id, Id pos = UINT32_MAX) {
        if (!id) throw StorageError{6, "System.ArgumentNullException"};
        auto& item = get(id);
        auto& owner = get(group.parent);
        if (group.kind == Rows) {
            if (item.kind != Row || item.state != detached || item.parent != group.parent) argument();
            validate(strings, id, item.pending);
            item.state = added;
            item.values.swap(item.pending);
            item.pending.clear();
            item.editing = false;
            rows_changed(group.parent, std::min<size_t>(pos, group.items.size()), false);
            if (pos >= group.items.size()) group.items.push_back(id);
            else group.items.insert(group.items.begin() + pos, id);
            return;
        }
        if (item.parent) argument();
        if (text(strings, item.name).empty()) {
            item.name = generated(strings, group);
            if (group.kind == Columns) item.ordinal_suffix = group.next_column - 1;
        }
        unique_name(strings, group, id, item.name, item.space ? item.space : space(owner));
        if (group.kind == Relations) {
            if (owner.kind != Set) unsupported();
            auto& parent = get(get(item.left).parent);
            auto& child = get(get(item.right).parent);
            if (parent.parent != group.parent || child.parent != group.parent) argument();
            for (auto other : group.items) {
                auto& link = get(other);
                if (link.left == item.left && link.right == item.right) argument();
            }
            get(parent.children).items.push_back(id);
            get(child.parents).items.push_back(id);
        } else if (group.kind == Columns && !get(owner.rows).items.empty() && (!item.nullable || item.unique))
            unsupported();
        if (group.kind == Columns) {
            ++owner.generation;
            if (item.initial) {
                for (auto row_id : get(owner.rows).items) {
                    auto& row = get(row_id);
                    if (version(row, current)) row.values[id] = item.initial;
                    if (version(row, original)) row.saved[id] = item.initial;
                    if (row.editing) row.pending[id] = item.initial;
                }
            }
        }
        group.items.push_back(id);
        item.parent = group.parent;
    }
    bool can_remove(const Record& group, Id id) {
        if (!id || index_of(group, id) == UINT32_MAX) return false;
        const auto& item = get(id);
        if (group.kind == Tables) return get(item.parents).items.empty() && get(item.children).items.empty();
        if (group.kind == Columns) {
            const auto& table = get(group.parent);
            if (item.unique) return false;
            for (auto rel : get(table.children).items) if (get(rel).left == id) return false;
            for (auto rel : get(table.parents).items) if (get(rel).right == id) return false;
        }
        return true;
    }
    void remove(Record& group, Id id) {
        if (!can_remove(group, id)) argument();
        auto& item = get(id);
        if (group.kind == Rows) { detach(id); return; }
        if (group.kind == Relations) {
            if (get(group.parent).kind != Set) unsupported();
            erase(get(get(get(item.left).parent).children), id);
            erase(get(get(get(item.right).parent).parents), id);
        }
        if (group.kind == Columns) {
            ++get(group.parent).generation;
            spend(records_.size());
            if (group.next_column > 1) {
                // The default suffix is reusable only when its last owner leaves.
                if (item.ordinal_suffix == group.next_column - 1) --group.next_column;
            }
            for (auto& r : records_) {
                if (r.kind == Row && r.parent == item.parent) {
                    r.values.erase(id);
                    r.pending.erase(id);
                    r.saved.erase(id);
                    r.errors.erase(id);
                }
            }
        }
        if (group.kind == Tables && !item.explicit_case) item.sensitive = sensitive(item);
        erase(group, id);
        item.parent = 0;
    }
    void clear(Record& group) {
        for (auto id : group.items) if (!can_remove(group, id)) argument();
        while (!group.items.empty()) remove(group, group.items.back());
        group.next_column = 1;
    }
    Id collection(StringPool& strings, Record& group, const Call& call, const Args& args) {
        const auto op = static_cast<Op>(call.id);
        const auto& params = call.signature.parameters;
        const Id x = arg(args);
        spend(group.items.size() + 1);
        if (op == Op::Count) return static_cast<Id>(group.items.size());
        if (op == Op::Synchronized || op == Op::ReadOnly) return 0;
        if (op == Op::Clear) {
            if (group.kind == Rows) update(strings, group.parent, Op::Clear);
            else clear(group);
            return 0;
        }
        if (op == Op::Insert) {
            const Id pos = arg(args, 1);
            if (pos > INT32_MAX) throw StorageError{6, "System.IndexOutOfRangeException"};
            add(strings, group, x, pos);
            return 0;
        }
        if (op == Op::Add || op == Op::TypedColumn) {
            const Id id = call.signature.result.kind == Kind::Void ? x :
                          construct(strings, static_cast<Tag>(call.signature.result.token), args);
            add(strings, group, id);
            return id;
        }
        const auto id = params.front().kind == Kind::String ?
                        lookup(strings, group, x, params.size() == 2, arg(args, 1)) :
                        params.front().kind == Kind::I32 ? at(group, x) : x;
        switch (op) {
        case Op::Item: return id;
        case Op::IndexOf: return index_of(group, id);
        case Op::Contains: return id != 0;
        case Op::CanRemove: return can_remove(group, id);
        case Op::Remove: case Op::RemoveAt: remove(group, id); return 0;
        default: unsupported();
        }
    }

#include "vm/typed/data_view.inc"

    uint64_t dispatch(StringPool& strings, Id id, const Call& call, const Args& args) {
        const auto op = static_cast<Op>(call.id);
        const bool setter = !call.signature.parameters.empty();
        const Id x = arg(args);
        if (op == Op::Create) {
            if (call.owner.token == View) {
                if (setter && !x) throw StorageError{6, "System.ArgumentNullException"};
                auto handle = view(x, 0);
                if (call.signature.parameters.size() == 4) {
                    if (!text(strings, arg(args, 1)).empty() || !text(strings, arg(args, 2)).empty()) unsupported();
                    get(handle).filter = filter(arg(args, 3));
                }
                return handle;
            }
            if (call.owner.token == Manager) return create(Manager, x);
            if (call.owner.token == Set && setter && text(strings, x).empty()) argument();
            return construct(strings, static_cast<Tag>(call.owner.token), args);
        }
        auto& r = get(id);
        if (!assignable(call.owner.token, r.kind)) throw StorageError{3, "invalid data container receiver"};
        if (r.kind >= Tables && r.kind <= Relations) return collection(strings, r, call, args);
        if (r.kind == View) return view_call(strings, id, call, args);
        if (r.kind == RowView) return row_view_call(strings, r, call, args);
        switch (op) {
        case Op::DefaultManager: return manager(id);
        case Op::DefaultView:
            if (!r.default_view) {
                r.default_view = view(id, r.parent ? manager(r.parent) : 0);
                get(r.default_view).locked = true;
            }
            return r.default_view;
        case Op::CreateView:
            if (!r.parent || !x || get(x).parent != r.parent) unsupported();
            return view(x, id);
        case Op::Clone: case Op::Copy: case Op::GetChanges:
            if (setter && x > 31) throw StorageError{6, "System.ArgumentOutOfRangeException"};
            return table_copy(id, op, setter ? x : added | deleted | modified);
        case Op::Name:
            if (setter) rename(strings, id, x);
            return nonnull(strings, r.name);
        case Op::Namespace:
            if (setter) {
                if (r.kind == Table && r.parent)
                    unique_name(strings, get(get(r.parent).tables), id, r.name, x ? x : space(get(r.parent)));
                r.space = x;
            }
            return nonnull(strings, space(r));
        case Op::Prefix:
            if (setter) r.prefix = x;
            return nonnull(strings, r.prefix);
        case Op::Caption:
            if (setter) r.caption = nonnull(strings, x);
            return r.caption ? r.caption : nonnull(strings, r.name);
        case Op::CaseSensitive:
            if (setter) {
                const bool old = r.sensitive, explicit_old = r.explicit_case;
                r.explicit_case = true;
                r.sensitive = x != 0;
                try {
                    if (r.kind == Table) validate_table(strings, id);
                    else for (auto table : get(r.tables).items) validate_table(strings, table);
                } catch (...) { r.sensitive = old; r.explicit_case = explicit_old; throw; }
            }
            return sensitive(r);
        case Op::Enforce:
            if (setter) {
                const bool old = r.enforce;
                r.enforce = x != 0;
                try {
                    if (r.enforce) for (auto table : get(r.tables).items) validate_table(strings, table);
                } catch (...) { r.enforce = old; throw; }
            }
            return r.enforce;
        case Op::Minimum:
            if (setter && x > INT32_MAX) argument();
            if (setter) r.capacity = x;
            return r.capacity;
        case Op::Initialized: return r.initialized;
        case Op::BeginInit: r.initialized = false; return 0;
        case Op::EndInit: r.initialized = true; return 0;
        case Op::Display: case Op::Expression: return strings.create(u"");
        case Op::Format: case Op::Increment: case Op::Nested: return 0;
        case Op::Schema: return 1;
        case Op::DateMode: return 3;
        case Op::Seed: if (setter) r.seed = args[0].bits; return r.seed;
        case Op::Step:
            if (setter) {
                if (!args[0].bits) argument();
                r.step = args[0].bits;
            }
            return r.step;
        case Op::ReadOnly: if (setter) r.read_only = x != 0; return r.read_only;
        case Op::Length: case Op::Unique: case Op::AllowNull:
            if (setter) {
                const auto length = r.length;
                const bool unique = r.unique, nullable = r.nullable;
                if (op == Op::Length) {
                    if (r.field_type != Kind::String && x <= INT32_MAX) argument();
                    r.length = x > INT32_MAX ? UINT32_MAX : x;
                }
                else if (op == Op::Unique) r.unique = x != 0;
                else r.nullable = x != 0;
                try { if (r.parent) validate_table(strings, r.parent); }
                catch (...) { r.length = length; r.unique = unique; r.nullable = nullable; throw; }
            }
            if (op == Op::Length) return r.length;
            return op == Op::Unique ? r.unique : r.nullable;
        case Op::Mapping:
            if (setter) {
                if (x == 3) unsupported(); // SimpleContent constrains table schema
                if (x < 1 || x > 4) throw StorageError{6, "System.ArgumentOutOfRangeException"};
                r.mapping = x;
            }
            return r.mapping;
        case Op::Owner: return r.parent;
        case Op::Ordinal: return r.parent ? index_of(get(get(r.parent).columns), id) : UINT32_MAX;
        case Op::SetOrdinal: {
            if (!r.parent) argument();
            auto& columns = get(get(r.parent).columns);
            if (x >= columns.items.size()) throw StorageError{6, "System.ArgumentOutOfRangeException"};
            if (index_of(columns, id) != x) ++get(r.parent).generation;
            erase(columns, id);
            columns.items.insert(columns.items.begin() + x, id);
            return 0;
        }
        case Op::Tables: return r.tables;
        case Op::Columns: return r.columns;
        case Op::Rows: return r.rows;
        case Op::Relations: return r.relations;
        case Op::Children: return r.children;
        case Op::Parents: return r.parents;
        case Op::Parent: return get(r.left).parent;
        case Op::Child: return get(r.right).parent;
        case Op::Reset:
            if (r.kind == Set) {
                clear(get(r.relations));
                clear(get(r.tables));
            } else {
                if (!get(r.parents).items.empty() || !get(r.children).items.empty()) unsupported();
                update(strings, id, Op::Clear);
                for (auto column : get(r.columns).items) get(column).unique = false;
                clear(get(r.columns));
            }
            return 0;
        case Op::Changes:
            if (setter && x > 31) throw StorageError{6, "System.ArgumentOutOfRangeException"};
            for (auto table : get(r.tables).items) {
                for (auto row : get(get(table).rows).items) {
                    spend(1);
                    if (get(row).state & (setter ? x : added | deleted | modified)) return 1;
                }
            }
            return 0;
        case Op::NewRow: return create(Row, id);
        case Op::Errors: return errors(r);
        case Op::Error:
            if (setter) r.error = text(strings, x).empty() ? 0 : x;
            return nonnull(strings, r.error);
        case Op::ClearErrors: r.error = 0; r.errors.clear(); return 0;
        case Op::RowState: return r.state;
        case Op::HasVersion: return version(r, x);
        case Op::GetParent: return get_parent(strings, r, call, args);
        case Op::Cell: case Op::ColumnError: case Op::IsNull:
            return row_value(strings, id, call, args);
        default:
            if (r.kind == Row) change(strings, id, op);
            else if (r.kind == Table) update(strings, id, op);
            else if (r.kind == Set) for (auto table : get(r.tables).items) update(strings, table, op);
            else unsupported();
            return 0;
        }
    }

#include "vm/typed/data_fields.inc"
#include "vm/typed/data_reader.inc"

public:
    void close_reader(Id id) {
        if (!readers_.count(id)) throw StorageError{3, "invalid data reader handle"};
        readers_.at(id).closed = true;
    }
    // MissingSchemaAction.Add creates a detached object. It is the data
    // adapter's job to add the returned object to its destination collection.
    Id mapped_schema(StringPool& strings, Id owner, Id name, bool table, Id action) {
        if (!owner) throw StorageError{6, "System.ArgumentNullException"};
        if (text(strings, name).empty()) return 0;
        auto& parent = get(owner);
        if (parent.kind != (table ? Set : Table)) throw StorageError{3, "schema owner mismatch"};
        auto& group = get(table ? parent.tables : parent.columns);
        const auto found = lookup(strings, group, name);
        if (found) return found;
        if (action == 2) return 0;
        if (action == 3) invalid();
        if (action != 1 && action != 4) throw StorageError{6, "System.ArgumentOutOfRangeException"};
        const auto id = create(table ? Table : Column);
        get(id).name = name;
        return id;
    }

    Id provider_table(StringPool& strings) {
        const auto id = create(Table);
        auto& table = get(id);
        table.name = strings.create(u"DbProviderFactories");
        for (const auto* name : {u"Name", u"Description", u"InvariantName", u"AssemblyQualifiedName"}) {
            const auto column = create(Column, id);
            auto& item = get(column);
            item.name = strings.create(name);
            item.read_only = true;
            if (std::u16string_view(name) == u"InvariantName") {
                item.unique = true;
                item.nullable = false;
            }
            get(table.columns).items.push_back(column);
        }
        return id;
    }

    void add_provider(StringPool& strings, Id table, Id name, Id type) {
        auto& item = get(table);
        const auto& columns = get(item.columns).items;
        const auto row_id = create(Row, table);
        auto& row = get(row_id);
        row.editing = false;
        row.state = added;
        row.values[columns.at(0)] = strings.create(u"");
        row.values[columns.at(1)] = strings.create(u"");
        row.values[columns.at(2)] = name;
        row.values[columns.at(3)] = type;
        validate(strings, row_id, row.values);
        get(item.rows).items.push_back(row_id);
    }

    Number invoke(const Call& call, Id receiver, Args args, StringPool& strings, Storage& storage) {
        spend(1);
        const auto op = static_cast<Op>(call.id);
        if (op >= Op::OpenReader || (op == Op::Create && call.owner.token == Reader))
            return reader_call(call, receiver, args, strings, storage);
        if (op == Op::DataType || op == Op::DefaultValue)
            return column_value(call, receiver, args, strings, storage);
        if (op >= Op::FieldInt && op <= Op::FieldObject)
            return field_access(call, args, strings, storage);
        if (op == Op::AddValues || op == Op::ItemArray)
            return row_array(call, receiver, args, strings, storage);
        if ((op == Op::Create || op == Op::TypedColumn) &&
            call.signature.parameters.size() >= 2 && call.signature.parameters[1].kind == Kind::RuntimeType) {
            args[1].kind = Kind::RuntimeType;
            if (!arg(args, 1)) throw StorageError{6, "System.ArgumentNullException"};
        }
        if (op == Op::Cell) {
            auto& item = get(receiver);
            const auto& row = item.kind == RowView ? get(item.row) : item;
            const auto& column = get(column_id(strings, row, args[0]));
            if (call.signature.result.kind == Kind::Void) {
                if (!args[1].bits && column.field_type != Kind::String) argument();
                args[1] = {Kind::String, input_text(strings, storage, column, args[1])};
            } else {
                const auto value = static_cast<Id>(dispatch(strings, receiver, call, args));
                return boxed(strings, storage, column.field_type, value);
            }
        }
        const auto bits = dispatch(strings, receiver, call, args);
        auto kind = call.id ? call.signature.result.kind : Kind::DataContainer;
        if (kind == Kind::Object) kind = Kind::String; // only non-null string cells escape
        return {kind, bits};
    }
};

}  // namespace novaclr::vm::typed::relational
#endif
