    // Store typed scalar cells as canonical text IDs, never as GC references.
    // Object reads materialize an independent box at the point of use.
    static Kind column_kind(Id type) {
        if (!type) throw StorageError{6, "System.ArgumentNullException"};
        const auto kind = static_cast<Kind>(type);
        if (kind != Kind::String && kind != Kind::I32 && kind != Kind::Boolean) unsupported();
        return kind;
    }

    static Number boxed(StringPool& strings, Storage& storage, Kind type, Id value) {
        if (!value) return {Kind::Object, storage.db_null()};
        if (type == Kind::String) return {Kind::String, value};
        const auto raw = scalar_parse(strings.text(value), 7, type == Kind::I32 ? 8 : 2);
        return {Kind::Object, storage.box(interp::signed_bits(static_cast<uint32_t>(raw.bits)), type)};
    }

    Id input_text(StringPool& strings, Storage& storage, const Record& column, Number value,
                  bool default_value = false) {
        if (!value.bits || (value.kind == Kind::Object && storage.is_db_null(static_cast<Id>(value.bits)))) return 0;
        const auto id = static_cast<Id>(value.bits);
        const auto type = column.field_type;
        if (value.kind == Kind::String && type == Kind::String) return id;
        if (value.kind == Kind::Object) {
            const bool is_int = storage.boxed(id, Kind::I32);
            if (!is_int && !storage.boxed(id, Kind::Boolean)) unsupported();
            const auto n = storage.unbox(id, is_int ? Kind::I32 : Kind::Boolean);
            if (type == Kind::Boolean || (!is_int && type == Kind::String))
                return strings.create(n ? u"True" : u"False");
            return strings.create(builder_scalar(8, static_cast<uint32_t>(n)));
        }
        if (value.kind != Kind::String) unsupported();
        const auto& raw = strings.text(id);
        spend(raw.size() + 1);
        const auto tag = static_cast<uint8_t>(type == Kind::Boolean ? 2 : 8);
        try {
            const auto parsed = scalar_parse(raw, 7, tag);
            return strings.create(builder_scalar(tag, parsed.bits));
        } catch (const StorageError& error) {
            if (error.status == 6 && !default_value) argument();
            throw;
        }
    }

    Number column_value(const Call& call, Id id, const Args& args, StringPool& strings,
                        Storage& storage) {
        auto& column = get(id);
        const auto op = static_cast<Op>(call.id);
        const bool setter = !call.signature.parameters.empty();
        if (op == Op::DataType) {
            if (!setter) return {Kind::RuntimeType, static_cast<Id>(column.field_type)};
            const auto kind = column_kind(arg(args));
            if (kind == column.field_type) return {};
            if (column.parent && !get(get(column.parent).rows).items.empty()) argument();
            auto changed = column;
            changed.field_type = kind;
            if (changed.initial) changed.initial = input_text(strings, storage, changed,
                                                               {Kind::String, changed.initial});
            column = std::move(changed);
            return {};
        }
        if (!setter) return boxed(strings, storage, column.field_type, column.initial);
        column.initial = input_text(strings, storage, column, args[0], true);
        return {};
    }

    Number field_access(const Call& call, const Args& args, StringPool& strings,
                        Storage& storage) {
        const auto id = arg(args);
        if (!id) throw StorageError{6, "System.ArgumentNullException"};
        const auto& row = get(id);
        if (!arg(args, 1) && call.signature.parameters[1].kind != Kind::I32)
            throw StorageError{6, "System.ArgumentNullException"};
        const auto key = column_id(strings, row, args[1]);
        const auto& column = get(key);
        const auto op = static_cast<Op>(call.id);
        const auto expected = op == Op::FieldText ? Kind::String : op == Op::FieldBool ? Kind::Boolean :
                              op == Op::FieldInt ? Kind::I32 : Kind::Object;
        if (call.signature.result.kind == Kind::Void) {
            auto value = args[2];
            if (expected == Kind::I32 || expected == Kind::Boolean)
                value = {Kind::Object, storage.box(interp::signed_bits(arg(args, 2)), expected)};
            const auto text_id = input_text(strings, storage, column, value);
            Args input{};
            input[0] = args[1];
            input[1] = {Kind::String, text_id};
            row_value(strings, id, call, input);
            return {};
        }
        const auto version_id = call.signature.parameters.size() == 3 ? arg(args, 2) : default_version;
        const auto value = cell(values(row, version_id), key);
        if (!value && (expected == Kind::Object || expected == Kind::String)) return {Kind::Null, 0};
        if (expected == Kind::Object) return boxed(strings, storage, column.field_type, value);
        return read_scalar(strings, value, column.field_type, expected);
    }

    static Number read_scalar(StringPool& strings, Id value, Kind type, Kind expected) {
        if (!value || type != expected) throw StorageError{6, "System.InvalidCastException"};
        if (type == Kind::String) return {Kind::String, value};
        return {Kind::I32, scalar_parse(strings.text(value), 7, type == Kind::Boolean ? 2 : 8).bits};
    }

    void initialize_row(Record& row) {
        const auto& columns = get(get(row.parent).columns).items;
        spend(columns.size());
        for (auto id : columns) if (get(id).initial) row.pending[id] = get(id).initial;
    }

    Id copy_values(const Record& row, Id array, Storage& storage, StringPool& strings) {
        if (!array) throw StorageError{6, "System.ArgumentNullException"};
        const auto& columns = get(get(row.parent).columns).items;
        const auto count = std::min(static_cast<Id>(columns.size()), static_cast<Id>(storage.length(array)));
        spend(count);
        const auto& record = values(row, default_version);
        for (Id i = 0; i < count; ++i) {
            const auto column = columns[i];
            const auto value = boxed(strings, storage, get(column).field_type, cell(record, column));
            storage.set_object_element(array, static_cast<int32_t>(i),
                                       {static_cast<Id>(value.bits), value.kind});
        }
        return count;
    }

    Number row_array(const Call& call, Id id, const Args& args, StringPool& strings,
                     Storage& storage) {
        const bool inserting = static_cast<Op>(call.id) == Op::AddValues;
        const auto row_id = inserting ? create(Row, get(id).parent) : id;
        auto& row = get(row_id);
        const auto& columns = get(get(row.parent).columns).items;
        if (!inserting && call.signature.parameters.empty()) {
            const auto array = storage.object_array(static_cast<int32_t>(columns.size()));
            copy_values(row, array, storage, strings);
            return {Kind::ObjectArray, array};
        }
        const auto source = arg(args);
        if (!source && !inserting) throw StorageError{6, "System.ArgumentNullException"};
        if (row.state == deleted) throw StorageError{6, "System.Data.DeletedRowInaccessibleException"};
        const auto length = source ? static_cast<Id>(storage.length(source)) : 0;
        if (length > columns.size()) argument();
        spend(columns.size());
        auto proposed_values = row.editing ? row.pending : row.values;
        for (Id i = 0; i < length; ++i) {
            const auto item = storage.object_element(source, static_cast<int32_t>(i));
            if (!item.bits) continue;
            const auto column = columns[i];
            auto& descriptor = get(column);
            if (descriptor.read_only && row.state != detached)
                throw StorageError{6, "System.Data.ReadOnlyException"};
            const auto value = input_text(strings, storage, descriptor, {item.kind, item.bits});
            if (value) proposed_values[column] = value;
            else proposed_values.erase(column);
        }
        const bool begin = !row.editing;
        row.pending = std::move(proposed_values);
        row.editing = true;
        if (inserting) {
            add(strings, get(id), row_id);
            return {Kind::DataContainer, row_id};
        }
        if (begin) {
            try { end_edit(strings, row_id); }
            catch (...) { row.editing = false; row.pending.clear(); throw; }
        }
        return {};
    }
