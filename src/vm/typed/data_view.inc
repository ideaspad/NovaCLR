// Included in relational::Store. A view never owns a second copy of a row.
// Row identities remain stable while the projection is filtered or edited.
    static Id filter(Id mask) {
        if ((mask & ~62u) || (mask & 48u) == 48u) throw StorageError{6, "System.Data.DataException"};
        return mask;
    }

    Id manager(Id set) {
        auto& owner = get(set);
        if (!owner.default_view) owner.default_view = create(Manager, set);
        return owner.default_view;
    }
    Id view(Id table, Id owner) {
        const Id handle = create(View, table);
        get(handle).manager = owner;
        return handle;
    }
    static Id view_version(const Record& r, const Record& row) {
        return row.state == deleted || (row.state == modified && (r.filter & 32)) ? original : current;
    }
    std::vector<Id> displayed(const Record& r) {
        std::vector<Id> result;
        if (!r.parent) return result;
        const auto& rows = get(get(r.parent).rows).items;
        spend(rows.size() + 1);
        for (auto id : rows) {
            const auto state = get(id).state;
            if (r.filter & (state == modified ? 48u : state)) result.push_back(id);
        }
        if (r.new_row) result.push_back(r.new_row);
        return result;
    }
    Id row_view(Id owner, Id id) {
        auto& cache = get(owner).view_rows;
        auto& handle = cache[id];
        if (!handle) {
            handle = create(RowView, owner);
            get(handle).row = id;
        }
        return handle;
    }
    void finish_new(StringPool& strings, Record& r, bool accept) {
        if (!r.new_row) return;
        if (accept) add(strings, get(get(r.parent).rows), r.new_row);
        else change(strings, r.new_row, Op::Cancel);
        r.new_row = 0;
    }
    void view_delete(StringPool& strings, Record& r, Id row) {
        if (r.new_row == row) return finish_new(strings, r, false);
        if (!r.allow_delete) throw StorageError{6, "System.Data.DataException"};
        change(strings, row, Op::Delete);
    }
    uint64_t row_view_call(StringPool& strings, Record& item, const Call& call, const Args& args) {
        auto& owner = get(item.parent);
        auto& row = get(item.row);
        const bool pending = owner.new_row == item.row;
        const auto which = view_version(owner, row);
        switch (static_cast<Op>(call.id)) {
        case Op::Owner: return item.parent;
        case Op::RowView: return item.row;
        case Op::RowVersion: return which;
        case Op::IsEdit: return row.editing || item.deferred;
        case Op::IsNew: return pending;
        case Op::BeginEdit: item.deferred = true; return 0;
        case Op::Cancel: case Op::EndEdit: {
            const bool accept = static_cast<Op>(call.id) == Op::EndEdit;
            item.deferred = false;
            if (pending) finish_new(strings, owner, accept);
            else change(strings, item.row, accept ? Op::EndEdit : Op::Cancel);
            return 0;
        }
        case Op::Delete: view_delete(strings, owner, item.row); return 0;
        case Op::Cell:
            if (call.signature.result.kind == Kind::Void) {
                if ((!pending && !owner.allow_edit) || which == original)
                    throw StorageError{6, "System.Data.DataException"};
                if (item.deferred) change(strings, item.row, Op::BeginEdit);
                item.deferred = false;
            } else if (which == original) {
                const Id column = column_id(strings, row, args[0]);
                const Id value = cell(values(row, original), column);
                return value;
            }
            return row_value(strings, item.row, call, args);
        default: unsupported();
        }
    }
    uint64_t view_call(StringPool& strings, Id id, const Call& call, const Args& args) {
        auto& r = get(id);
        const auto op = static_cast<Op>(call.id);
        const auto x = arg(args);
        const bool setter = !call.signature.parameters.empty();
        switch (op) {
        case Op::ViewTable:
            if (setter && r.parent != x) {
                if (r.locked || r.manager) throw StorageError{6, "System.Data.DataException"};
                finish_new(strings, r, false);
                r.view_rows.clear();
                r.parent = x;
                r.filter = 22;
            }
            return r.parent;
        case Op::ViewManager: return r.manager;
        case Op::Initialized: return r.initialized;
        case Op::BeginInit: r.initialized = false; return 0;
        case Op::EndInit: r.initialized = true; return 0;
        case Op::AllowDelete: if (setter) r.allow_delete = x != 0; return r.allow_delete;
        case Op::AllowEdit: if (setter) r.allow_edit = x != 0; return r.allow_edit;
        case Op::AllowNew: if (setter) r.allow_new = x != 0; return r.allow_new;
        case Op::DefaultSort: if (setter) r.default_sort = x != 0; return r.default_sort;
        case Op::StateFilter: if (setter) r.filter = filter(x); return r.filter;
        case Op::Filter: case Op::Sort: return strings.create(u"");
        case Op::Count: return displayed(r).size();
        case Op::Item: case Op::Delete: {
            const auto rows = displayed(r);
            if (x >= rows.size()) missing();
            if (op == Op::Item) return row_view(id, rows[x]);
            view_delete(strings, r, rows[x]);
            return 0;
        }
        case Op::AddNew:
            if (!r.allow_new || !r.parent) throw StorageError{6, "System.Data.DataException"};
            finish_new(strings, r, true);
            r.new_row = create(Row, r.parent);
            return row_view(id, r.new_row);
        case Op::ToTable:
            if (!r.parent) invalid();
            return table_copy(r.parent, op, x, id);
        default: unsupported();
        }
    }

    Cells remap(const Cells& source, const Cells& columns) {
        spend(source.size());
        Cells copied;
        for (const auto& pair : source) copied.emplace(columns.at(pair.first), pair.second);
        return copied;
    }
    Id table_copy(Id source, Op op, Id arg0, Id view_id = 0) {
        const auto& table = get(source);
        const Id copy = create(Table);
        auto& result = get(copy);
        result.name = op == Op::ToTable && arg0 ? arg0 : table.name;
        result.sensitive = sensitive(table);
        result.explicit_case = table.explicit_case;
        result.prefix = table.prefix;
        result.space = space(table);
        if (op != Op::ToTable) result.capacity = table.capacity;
        Cells columns;
        for (const auto old : get(table.columns).items) {
            auto column = create(Column);
            get(column) = get(old);
            get(column).parent = copy;
            get(result.columns).items.push_back(column);
            columns[old] = column;
        }
        if (op == Op::Clone) return copy;
        const auto ids = view_id ? displayed(get(view_id)) : get(table.rows).items;
        for (const auto id : ids) {
            const auto& row = get(id);
            if (op == Op::GetChanges && !(row.state & arg0)) continue;
            const auto dest = create(Row, copy);
            auto& published = get(dest);
            published.editing = false;
            if (view_id) {
                const auto which = view_version(get(view_id), row) == original ? original : default_version;
                published.values = remap(values(row, which), columns);
                published.state = added;
            } else {
                published.state = row.state;
                published.values = remap(row.values, columns);
                published.saved = remap(row.saved, columns);
                published.errors = remap(row.errors, columns);
                published.error = row.error;
            }
            get(result.rows).items.push_back(dest);
        }
        if (op == Op::GetChanges && get(result.rows).items.empty()) return 0;
        return copy;
    }
