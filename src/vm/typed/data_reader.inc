    struct Cursor {
        std::vector<Id> tables;
        size_t result = 0, next = 0;
        Id active = 0, generation = 0;
        bool closed = false, failed = false, ended = false, has_rows = false;
        bool removed = false;

        Id table() const { return tables.at(result); }
    };
    std::map<Id, Cursor> readers_;

    void start_result(Cursor& reader) {
        const auto& table = get(reader.table());
        reader.next = 0;
        reader.active = 0;
        reader.removed = false;
        reader.ended = false;
        reader.failed = false;
        reader.generation = table.generation;
        reader.has_rows = !get(table.rows).items.empty();
    }

    Id open_reader(Id source) {
        if (!source) throw StorageError{6, "System.ArgumentNullException"};
        auto& owner = get(source);
        const auto id = create(Reader);
        auto& reader = readers_[id];
        if (owner.kind == Table) reader.tables.push_back(source);
        else if (owner.kind == Set) reader.tables = get(owner.tables).items;
        else throw StorageError{3, "invalid data reader source"};
        if (reader.tables.empty()) argument();
        spend(reader.tables.size());
        start_result(reader);
        return id;
    }

    // Mutations before a live cursor move its next index, without replacing
    // the row that it exposes. Once exhausted it cannot be restarted by Add.
    void rows_changed(Id table, size_t index, bool remove, bool clearing = false) {
        spend(readers_.size());
        const auto& rows = get(get(table).rows).items;
        for (auto& pair : readers_) {
            auto& c = pair.second;
            if (c.closed || c.ended || c.failed || c.tables.empty() || c.table() != table) continue;
            if (index < c.next) {
                // A detached current row moves the anchor to its predecessor.
                // Reading through the missing first anchor invalidates this
                // result. Table.Clear instead leaves a detached current row.
                if (remove && !clearing && c.active == rows.at(index)) {
                    c.active = index ? rows[index - 1] : 0;
                    c.removed = true;
                }
                if (remove) --c.next;
                else ++c.next;
            }
        }
    }

    static void require_open(const Cursor& reader) {
        if (reader.closed || reader.failed) invalid();
    }

    Number reader_call(const Call& call, Id receiver, const Args& args, StringPool& strings,
                       Storage& storage) {
        const auto op = static_cast<Op>(call.id);
        if (op == Op::OpenReader || op == Op::Create)
            return {Kind::DataContainer, open_reader(op == Op::OpenReader ? receiver : arg(args))};
        const auto id = call.signature.instance ? receiver : arg(args);
        if (!id) throw StorageError{6, "System.NullReferenceException"};
        if (!readers_.count(id)) throw StorageError{3, "invalid data reader handle"};
        auto& reader = readers_.at(id);
        if (op == Op::Close) { reader.closed = true; return {}; }
        if (op == Op::Closed) return {Kind::I32, reader.closed};
        if (op == Op::Affected && reader.closed && !reader.failed) return {Kind::I32, 0};
        if (op == Op::NextResult) {
            if (reader.closed) invalid();
            if (reader.result + 1 == reader.tables.size()) return {Kind::I32, 0};
            ++reader.result;
            start_result(reader);
            return {Kind::I32, 1};
        }
        require_open(reader);
        const auto& table = get(reader.table());
        if (reader.generation != table.generation) { reader.failed = true; invalid(); }
        if (op == Op::Depth || op == Op::Affected) return {Kind::I32, 0};
        if (op == Op::HasRows) return {Kind::I32, reader.has_rows};
        const auto& columns = get(table.columns);
        if (op == Op::FieldCount) return {Kind::I32, columns.items.size()};
        if (op == Op::Read) {
            if (reader.ended) return {Kind::I32, 0};
            const auto& rows = get(table.rows).items;
            while (reader.next < rows.size()) {
                spend(1);
                const auto row = rows[reader.next++];
                if (get(row).state == deleted) continue;
                reader.active = row;
                reader.removed = false;
                return {Kind::I32, 1};
            }
            reader.ended = true;
            return {Kind::I32, 0};
        }

        const auto pos = call.signature.instance ? 0u : 1u;
        const Id key = arg(args, pos);
        if (op == Op::ReadValues || op == Op::ReadValue || op == Op::ReadText ||
            op == Op::ReadInt || op == Op::ReadBool || op == Op::ReadNull) {
            if (!reader.active) { reader.failed = true; invalid(); }
            const auto& row = get(reader.active);
            if (reader.removed || row.state == deleted || row.state == detached)
                throw StorageError{6, "System.Data.DeletedRowInaccessibleException"};
            if (op == Op::ReadValues)
                return {Kind::I32, copy_values(row, key, storage, strings)};
        }
        Id ordinal = key;
        if (call.signature.parameters.at(pos).kind == Kind::String) {
            if (!key) throw StorageError{6, "System.ArgumentNullException"};
            const auto column = lookup(strings, columns, key);
            if (!column) argument();
            ordinal = index_of(columns, column);
        }
        if (op == Op::GetOrdinal) return {Kind::I32, ordinal};
        if (ordinal >= columns.items.size())
            throw StorageError{6, "System.ArgumentOutOfRangeException"};
        const auto column = columns.items[ordinal];
        const auto& field = get(column);
        const auto type = field.field_type;
        if (op == Op::FieldName) return {Kind::String, nonnull(strings, field.name)};
        if (op == Op::FieldType) return {Kind::RuntimeType, static_cast<Id>(type)};
        if (op == Op::FieldTypeName)
            return {Kind::String, strings.create(type == Kind::String ? u"String" :
                                                type == Kind::Boolean ? u"Boolean" : u"Int32")};
        const auto value = cell(values(get(reader.active), default_version), column);
        if (op == Op::ReadNull) return {Kind::I32, !value};
        if (op == Op::ReadValue) return boxed(strings, storage, type, value);
        const auto expected = op == Op::ReadInt ? Kind::I32 : op == Op::ReadBool ? Kind::Boolean : Kind::String;
        return read_scalar(strings, value, type, expected);
    }
