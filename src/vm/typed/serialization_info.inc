    // Entries belong to the same invocation as the exception snapshots. The
    // stored object is rooted independently of any local that supplied it.
    struct SerializedField {
        Value value;
        Value boxed;
        Kind scalar = Kind::Void;
        uint32_t declared = 0;
    };
    struct SerializedMembers {
        uint32_t type = 0;
        uint32_t name = 0;
        uint32_t assembly = 0;
        std::vector<uint32_t> order;
        std::map<std::u16string, SerializedField, std::less<>> fields;
    };
    std::vector<SerializedMembers> serialized_members_;
    size_t serialized_units_ = 0;
    size_t serialized_fields_ = 0;

    Value serialization_metadata(SerializedMembers& data, ExceptionOp op, const std::vector<Value>& args,
                                 Location site) {
        using Op = ExceptionOp;
        switch (op) {
        case Op::InfoType: return {data.type, Kind::RuntimeType};
        case Op::InfoSetType:
            if (!args[0].bits) null_serialization_argument("type", site);
            if (data.type != args[0].bits) {
                data.type = args[0].bits;
                data.name = data.assembly = 0;
            }
            return {};
        case Op::InfoNamed: return Value::number(data.name != 0);
        case Op::InfoAssemblyNamed: return Value::number(data.assembly != 0);
        case Op::InfoSetAssembly: case Op::InfoSetName:
            if (!args[0].bits) null_serialization_argument("value", site);
            if (op == Op::InfoSetAssembly) data.assembly = args[0].bits;
            else data.name = args[0].bits;
            return {};
        case Op::InfoName: case Op::InfoAssembly: {
            const auto explicit_name = op == Op::InfoName ? data.name : data.assembly;
            if (explicit_name) return {explicit_name, Kind::String};
            const auto* scalar = projected_kind_id(data.type)
                ? serialization::field(static_cast<Kind>(data.type)) : nullptr;
            if (!scalar && data.type != static_cast<uint32_t>(Kind::Object))
                site.error(5, "serialization metadata for unprojected type");
            if (op == Op::InfoName)
                return {strings_.create(scalar ? scalar->full_name : u"System.Object"), Kind::String};
            return {strings_.create(u"System.Private.CoreLib, Version=10.0.0.0, Culture=neutral, "
                                    u"PublicKeyToken=7cec85d7bea7798e"), Kind::String};
        }
        default: site.error(3, "invalid serialization metadata operation");
        }
    }

    SerializedField serialized_object(Value input, Location site) {
        SerializedField result{input, input};
        if (!input.bits) return result;
        if (input.kind == Kind::String) {
            result.scalar = Kind::String;
            return result;
        }
        if (input.kind != Kind::Object || boxed_enums_.count(input.bits))
            site.error(5, "unsupported serialization object");
        const auto date = boxed_dates_.find(input.bits);
        if (date != boxed_dates_.end() && date->second.kind == Kind::DateTime) {
            result.scalar = Kind::DateTime;
            result.value = Value::from(date->second);
            return result;
        }
        for (const auto& f : serialization::fields) {
            if (f.kind == Kind::DateTime || f.kind == Kind::Decimal || f.kind == Kind::String) continue;
            if (!storage_.boxed(input.bits, f.kind)) continue;
            result.scalar = f.kind;
            if (f.stack == Kind::I32) result.value = Value::number(storage_.unbox(input.bits, f.kind));
            else result.value = Value::from({f.stack, storage_.unbox_i64(input.bits, f.kind)});
            return result;
        }
        site.error(5, "unsupported serialization box");
    }

    void serialization_add(SerializedMembers& data, ExceptionOp op, const std::vector<Value>& args,
                           Location site) {
        if (op == ExceptionOp::AddTypedObject && !args[2].bits) null_serialization_argument("type", site);
        const auto& name = strings_.text(args[0].bits);
        if (data.fields.find(name) != data.fields.end())
            serialization_failure(u"Cannot add the same member twice to a SerializationInfo object.", site);
        if (serialized_fields_ >= 65536 || name.size() > 1048576 - serialized_units_)
            site.error(7, "serialization field budget exhausted");
        SerializedField entry{};
        if (op == ExceptionOp::AddObject || op == ExceptionOp::AddTypedObject) {
            entry = serialized_object(args[1], site);
            if (op == ExceptionOp::AddTypedObject && entry.scalar != Kind::Void &&
                args[2].bits != static_cast<uint32_t>(Kind::Object) &&
                args[2].bits != static_cast<uint32_t>(entry.scalar))
                site.error(5, "serialization declared type differs from value");
        } else {
            for (const auto& f : serialization::fields) if (f.add == op) entry.scalar = f.kind;
            if (entry.scalar == Kind::Void) site.error(3, "invalid serialization field operation");
            entry.value = args[1];
            auto& bits = entry.value.bits;
            switch (entry.scalar) {
            case Kind::Boolean: case Kind::U8: bits &= 0xffu; break;
            case Kind::I8: bits = ((bits & 0xffu) ^ 0x80u) - 0x80u; break;
            case Kind::Character: case Kind::U16: bits &= 0xffffu; break;
            case Kind::I16: bits = ((bits & 0xffffu) ^ 0x8000u) - 0x8000u; break;
            default: break;
            }
        }
        entry.declared = op == ExceptionOp::AddTypedObject ? args[2].bits :
            static_cast<uint32_t>(entry.scalar == Kind::Void ? Kind::Object : entry.scalar);
        data.order.push_back(args[0].bits);
        data.fields.emplace(name, entry);
        serialized_units_ += name.size();
        ++serialized_fields_;
    }

    Value serialization_box(SerializedField& entry, Location site) {
        if (entry.scalar == Kind::Void) return {0, Kind::Object};
        if (entry.boxed.bits) return entry.boxed;
        const auto& value = entry.value;
        uint32_t id = 0;
        if (value.kind == Kind::I32) id = storage_.box(value.integer(), entry.scalar);
        else if (value.wide()) id = storage_.box_i64(value.numeric().bits, entry.scalar);
        else if (value.kind == Kind::DateTime) {
            id = storage_.object(0);
            boxed_dates_[id] = value.numeric();
        } else site.error(5, "unsupported serialization field box");
        entry.boxed = {id, Kind::Object};
        return entry.boxed;
    }

    Value serialization_convert(const SerializedField& entry, const serialization::Scalar& dest, Location site) {
        if (entry.scalar == dest.kind) return entry.value;
        if (entry.scalar == Kind::Void) {
            if (dest.kind == Kind::String) return {0, Kind::String};
            null_serialization_argument("value", site);
        }
        const auto* from = serialization::field(entry.scalar);
        if (!from) site.error(3, "invalid serialized field type");
        if (!from->tag || !dest.tag) site.error(5, "unsupported DateTime serialization conversion");
        const auto number = entry.value.numeric();
        const ConvertArgument input{number, 0, 0};
        Call conversion{};
        conversion.id = (static_cast<uint32_t>(dest.tag) << 8) | from->tag;
        const auto result = convert_value(conversion, &input, strings_, bytes_, chars_, storage_, decimals_);
        return Value::from({dest.stack, result.bits});
    }

    Value serialization_read(SerializedMembers& data, ExceptionOp op, const std::vector<Value>& args, Location site) {
        const auto& name = strings_.text(args[0].bits);
        if (op == ExceptionOp::InfoValue && !args[1].bits) null_serialization_argument("type", site);
        const auto found = data.fields.find(name);
        if (found == data.fields.end()) serialization_failure(u"Member '" + name + u"' was not found.", site);
        auto& entry = found->second;
        if (op == ExceptionOp::InfoValue) {
            const auto type = args[1].bits;
            if (entry.scalar == Kind::Void || type == static_cast<uint32_t>(entry.scalar) ||
                type == static_cast<uint32_t>(Kind::Object)) return serialization_box(entry, site);
            const auto* dest = projected_kind_id(type) ? serialization::field(static_cast<Kind>(type)) : nullptr;
            if (!dest) site.error(5, "serialization target type not supported");
            auto value = serialization_convert(entry, *dest, site);
            if (value.kind == Kind::String) return value;
            SerializedField converted{value, {}, dest->kind};
            return serialization_box(converted, site);
        }
        for (const auto& dest : serialization::fields)
            if (dest.get == op) return serialization_convert(entry, dest, site);
        site.error(3, "invalid serialization lookup operation");
    }


    Value serialization_formatter(ExceptionOp op, Value receiver, const std::vector<Value>& args, Location site) {
        site.nonnull(receiver);
        if (receiver.bits > formatter_count_) site.error(3, "invalid formatter converter");
        if (!args[0].bits) null_serialization_argument("value", site);
        auto source = serialized_object(args[0], site);
        const serialization::Scalar* target = nullptr;
        if (op == ExceptionOp::InfoConvert) {
            const auto id = args[1].bits;
            if (!id) null_serialization_argument("conversionType", site);
            if (id == static_cast<uint32_t>(Kind::Object)) return args[0];
            if (projected_kind_id(id)) target = serialization::field(static_cast<Kind>(id));
        } else if (op == ExceptionOp::InfoConvertCode) {
            const auto code = args[1].bits;
            if (code == 1) return args[0];
            if (code == 0 || code == 2) throw StorageError{6, "System.InvalidCastException"};
            if (code == 17 || code > 18) throw StorageError{6, "System.ArgumentException"};
            if (code == 16) target = serialization::field(Kind::DateTime);
            else if (code == 18) target = serialization::field(Kind::String);
            else if (code == 15) target = serialization::field(Kind::Decimal);
            else for (const auto& f : serialization::fields) if (f.tag + 1u == code) target = &f;
        } else {
            for (const auto& dest : serialization::fields)
                if (op == dest.get) return serialization_convert(source, dest, site);
            site.error(3, "invalid formatter operation");
        }
        if (!target) site.error(5, "unsupported formatter target type");
        const auto result = serialization_convert(source, *target, site);
        if (result.kind == Kind::String) return result;
        SerializedField converted{result, {}, target->kind};
        return serialization_box(converted, site);
    }

    struct SerializationCursor {
        uint32_t info;
        size_t count;
        size_t position = 0;
    };
    std::vector<SerializationCursor> serialization_cursors_;

    Value serialization_enumerate(ExceptionOp op, Value receiver, Location site) {
        site.nonnull(receiver);
        if (op == ExceptionOp::InfoEnumerate) {
            if (serialized_.at(receiver.bits - 1)) site.error(5, "exception snapshot enumeration not supported");
            if (serialization_cursors_.size() >= 65536) site.error(7, "serialization cursor limit");
            // Capture the original count but use the same boxed entries on every pass.
            const auto count = serialized_members_.at(receiver.bits - 1).order.size();
            serialization_cursors_.push_back({receiver.bits, count});
            return {static_cast<uint32_t>(serialization_cursors_.size()), Kind::SerializationInfo};
        }
        auto& cursor = serialization_cursors_.at(receiver.bits - 1);
        if (op == ExceptionOp::InfoReset) {
            cursor.position = 0;
            return {};
        }
        if (op == ExceptionOp::InfoMoveNext) {
            if (cursor.position <= cursor.count) ++cursor.position;
            return Value::number(cursor.position <= cursor.count);
        }
        if (cursor.position == 0 || cursor.position > cursor.count)
            throw StorageError{6, "System.InvalidOperationException"};
        auto& info = serialized_members_.at(cursor.info - 1);
        const auto name = info.order.at(cursor.position - 1);
        if (op == ExceptionOp::InfoCurrentName) return {name, Kind::String};
        auto& entry = info.fields.at(strings_.text(name));
        if (op == ExceptionOp::InfoCurrentType) return {entry.declared, Kind::RuntimeType};
        if (op == ExceptionOp::InfoCurrentValue) return serialization_box(entry, site);
        site.error(3, "invalid serialization iterator operation");
    }
