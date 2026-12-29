// Only members applicable to the concrete in-memory reader are admitted.
// IDataRecord and IDataReader share the same object as its DbDataReader view.
inline bool bind_record(const BindingRequest& request, Tag owner, Call& result) {
    const auto name = request.name;
    const bool extension = owner == ReaderExtensions;
    const auto accept = [&](Op op, Tag out, std::initializer_list<Tag> args) {
        auto shape = request.shape;
        if (!shape.take({static_cast<uint8_t>(extension ? 0 : 0x20),
                         static_cast<uint8_t>(args.size() + (extension ? 1 : 0))}) || !match(shape, out))
            return false;
        Signature sig{projected(out), {}, !extension};
        if (extension) {
            if (!match(shape, BaseReader)) return false;
            sig.parameters.push_back(projected(BaseReader));
        }
        for (const auto type : args) {
            if (!match(shape, type)) return false;
            sig.parameters.push_back(projected(type));
        }
        if (!shape.end()) return false;
        result = {std::move(sig), extension ? Type{} : projected(owner), request.token,
                  Builtin::DataContainer, static_cast<uint32_t>(op)};
        return true;
    };
    if (owner == Reader && name == ".ctor") return accept(Op::Create, Void, {Table});
    if (owner == Reader || owner == BaseReader || owner == ReaderInterface) {
        if (name == "Read") return accept(Op::Read, Bool, {});
        if (name == "Close" || (owner == BaseReader && name == "Dispose")) return accept(Op::Close, Void, {});
        if (name == "NextResult") return accept(Op::NextResult, Bool, {});
        if (name == "get_IsClosed") return accept(Op::Closed, Bool, {});
        if (name == "get_RecordsAffected") return accept(Op::Affected, I32, {});
        if (name == "get_Depth") return accept(Op::Depth, I32, {});
        if (owner == ReaderInterface) return false;
        if (name == "get_HasRows") return accept(Op::HasRows, Bool, {});
        if (name == "get_VisibleFieldCount" && owner == BaseReader) return accept(Op::FieldCount, I32, {});
    }
    if (!extension) {
        if (name == "get_FieldCount") return accept(Op::FieldCount, I32, {});
        if (name == "GetOrdinal") return accept(Op::GetOrdinal, I32, {Text});
        if (name == "GetName") return accept(Op::FieldName, Text, {I32});
        if (name == "get_Item") return accept(Op::ReadValue, Object, {I32}) || accept(Op::ReadValue, Object, {Text});
        if (name == "GetValues" || (name == "GetProviderSpecificValues" && owner != RecordInterface))
            return accept(Op::ReadValues, I32, {Objects});
    }
    const auto key = extension ? Text : I32;
    if (name == "GetBoolean") return accept(Op::ReadBool, Bool, {key});
    if (name == "GetInt32") return accept(Op::ReadInt, I32, {key});
    if (name == "GetString") return accept(Op::ReadText, Text, {key});
    if (name == "GetDataTypeName") return accept(Op::FieldTypeName, Text, {key});
    if (name == "GetFieldType" || (name == "GetProviderSpecificFieldType" && owner != RecordInterface))
        return accept(Op::FieldType, RuntimeType, {key});
    if (name == "GetValue" || (name == "GetProviderSpecificValue" && owner != RecordInterface))
        return accept(Op::ReadValue, Object, {key});
    return name == "IsDBNull" && accept(Op::ReadNull, Bool, {key});
}

// Generic Field<T> and GetFieldValue<T> preserve the concrete method tag.
// In particular, Boolean and Int32 have the same stack kind but distinct
// boxed representations and are never interchangeable at a typed read.
inline bool bind_field_access(const BindingRequest& request, Call& result) {
    if (!request.instantiated || request.method_arity != 1 || request.method_argument_token ||
        request.int_comparer || request.forwarding_exception || (request.parent & 7u) != 1) return false;
    const auto type = static_cast<Tag>(request.method_argument_tag);
    if (type != Bool && type != I32 && type != Text && type != Object) return false;
    const auto parent = request.parent >> 3;
    if (request.name == "GetFieldValue") {
        const auto op = type == Text ? Op::ReadText : type == Bool ? Op::ReadBool :
                        type == I32 ? Op::ReadInt : Op::ReadValue;
        auto shape = request.shape;
        if (reference(request.module, parent, BaseReader) && shape.end({0x30, 1, 1, 0x1e, 0, 8})) {
            result = {{projected(type), {projected(I32)}, true}, projected(BaseReader),
                      request.token, Builtin::DataContainer, static_cast<uint32_t>(op)};
            return true;
        }
        if (!reference(request.module, parent, ReaderExtensions) ||
            !shape.take({0x10, 1, 2, 0x1e, 0}) || !match(shape, BaseReader) || !shape.end({14})) return false;
        result = {{projected(type), {projected(BaseReader), projected(Text)}, false}, {},
                  request.token, Builtin::DataContainer, static_cast<uint32_t>(op)};
        return true;
    }
    const bool setter = request.name == "SetField";
    if ((!setter && request.name != "Field") || !reference(request.module, parent, RowExtensions)) return false;
    auto shape = request.shape;
    if (!shape.take({0x10, 1})) return false;
    const bool third = shape.take({3});
    if (setter ? (!third || !shape.take({1})) : ((!third && !shape.take({2})) || !shape.take({0x1e, 0})))
        return false;
    if (!match(shape, Row)) return false;
    const auto key = match(shape, I32) ? I32 : match(shape, Text) ? Text : Column;
    if (key == Column && !match(shape, Column)) return false;
    Signature sig{projected(setter ? Void : type), {projected(Row), projected(key)}, false};
    if (setter) {
        if (!shape.take({0x1e, 0})) return false;
        sig.parameters.push_back(projected(type));
    } else if (third) {
        if (!match(shape, Version)) return false;
        sig.parameters.push_back(projected(Version));
    }
    if (!shape.end()) return false;
    const auto op = type == Text ? Op::FieldText : type == Bool ? Op::FieldBool :
                    type == I32 ? Op::FieldInt : Op::FieldObject;
    result = {std::move(sig), {}, request.token, Builtin::DataContainer, static_cast<uint32_t>(op)};
    return true;
}
