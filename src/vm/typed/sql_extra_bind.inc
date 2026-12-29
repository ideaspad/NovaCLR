// Additional SQL structs share the nullable scalar representation. Validate
// the entire CLR signature, including native Guid/DateTime and array shapes.
enum class ExtraOp : uint32_t {
    From = 768, FromText, ToText, Bytes, Wrap, Length, Item, ToGuid, ToBinary,
    DayTicks, TimeTicks
};

inline bool bind_extra(const BindingRequest& request, Type owner, Call& result) {
    const auto name = request.name;
    const Type blank{Kind::Void, 1}, bytes{Kind::ByteArray}, guid{Kind::GuidValue}, date{Kind::DateTime};
    const Type span{Kind::TimeSpan}, text{Kind::String, 14}, boolean = native_type(Boolean);
    const Type i32 = native_type(Int), i16 = native_type(Short), octet = native_type(Byte);
    const Type logical{Kind::SqlScalar, Boolean};
    const auto accept = [&](auto op, bool instance, Type out, std::initializer_list<Type> parameters) {
        auto shape = request.shape;
        const auto take = [&](Type type) {
            if (type == bytes) return shape.take({0x1d, 5});
            if (type == guid) return shape.take({0x11}) && shape.runtime("Guid");
            if (type == date) return shape.take({0x11}) && shape.runtime("DateTime");
            if (type == span) return shape.take({0x11}) && shape.runtime("TimeSpan");
            return value_signature(shape, type);
        };
        if (!shape.take({static_cast<uint8_t>(instance ? 0x20 : 0),
                         static_cast<uint8_t>(parameters.size())}) || !take(out)) return false;
        if (out.kind != Kind::SqlScalar) out.token = 0;
        Signature sig{out, {}, instance};
        for (auto p : parameters) {
            if (!take(p)) return false;
            if (p.kind != Kind::SqlScalar) p.token = 0;
            sig.parameters.push_back(p);
        }
        if (!shape.end()) return false;
        result = {std::move(sig), instance ? owner : Type{}, request.token, Builtin::SqlScalar,
                  static_cast<uint32_t>(op)};
        return true;
    };
    if (owner == text_type) {
        if (name == "ToSqlDateTime") return accept(ExtraOp::FromText, true, stamp_type, {});
        if (name == "ToSqlGuid") return accept(ExtraOp::FromText, true, guid_type, {});
        return name == "op_Explicit" && (accept(ExtraOp::ToText, false, owner, {stamp_type}) ||
                                         accept(ExtraOp::ToText, false, owner, {guid_type}));
    }
    if (!extra_type(owner)) return false;
    const auto native = owner == stamp_type ? date : owner == guid_type ? guid : bytes;
    if (name == ".ctor") {
        if (accept(Member::Constructor, true, blank, {native})) return true;
        if (owner == guid_type)
            return accept(Member::Constructor, true, blank, {text}) ||
                accept(Member::Constructor, true, blank, {bytes}) ||
                accept(Member::Constructor, true, blank,
                       {i32, i16, i16, octet, octet, octet, octet, octet, octet, octet, octet});
        if (owner != stamp_type) return false;
        return accept(Member::Constructor, true, blank, {i32, i32}) ||
            accept(Member::Constructor, true, blank, {i32, i32, i32}) ||
            accept(Member::Constructor, true, blank, {i32, i32, i32, i32, i32, i32}) ||
            accept(Member::Constructor, true, blank, {i32, i32, i32, i32, i32, i32, i32}) ||
            accept(Member::Constructor, true, blank, {i32, i32, i32, i32, i32, i32, native_type(Double)});
    }
    if (name == "op_Implicit") return accept(ExtraOp::From, false, owner, {native});
    if (name == "op_Explicit") {
        if (accept(Member::Value, false, native, {owner})) return true;
        if (owner != binary_type && accept(ExtraOp::FromText, false, owner, {text_type})) return true;
        if (owner == guid_type) return accept(ExtraOp::ToGuid, false, owner, {binary_type});
        return owner == binary_type && accept(ExtraOp::ToBinary, false, owner, {guid_type});
    }
    if (name == "get_IsNull") return accept(Member::IsNull, true, boolean, {});
    if (name == "get_Value") return accept(Member::Value, true, native, {});
    if (name == "CompareTo") return accept(Member::Compare, true, i32, {owner});
    if (name == "Equals" && accept(Member::Equals, true, boolean, {owner})) return true;
    if (owner != binary_type) {
        if (name == "Parse") return accept(Member::Parse, false, owner, {text});
        if (name == "ToSqlString") return accept(ExtraOp::ToText, true, text_type, {});
    }
    if (owner == binary_type) {
        if (name == "get_Length") return accept(ExtraOp::Length, true, i32, {});
        if (name == "get_Item") return accept(ExtraOp::Item, true, octet, {i32});
        if (name == "WrapBytes") return accept(ExtraOp::Wrap, false, owner, {bytes});
        if (name == "ToSqlGuid") return accept(ExtraOp::ToGuid, true, guid_type, {});
        if (name == "op_Addition" || name == "Add" || name == "Concat")
            return accept(Op::Add, false, owner, {owner, owner});
    } else if (owner == guid_type) {
        if (name == "ToByteArray") return accept(ExtraOp::Bytes, true, bytes, {});
        if (name == "ToSqlBinary") return accept(ExtraOp::ToBinary, true, binary_type, {});
    } else {
        if (name == "get_DayTicks") return accept(ExtraOp::DayTicks, true, i32, {});
        if (name == "get_TimeTicks") return accept(ExtraOp::TimeTicks, true, i32, {});
        if (name == "op_Addition" || name == "Add") return accept(Op::Add, false, owner, {owner, span});
        if (name == "op_Subtraction" || name == "Subtract") return accept(Op::Sub, false, owner, {owner, span});
    }
    for (const auto& f : functions)
        if (name == f.name && f.integral && f.op >= Op::Equal && f.op <= Op::GreaterEqual)
            return accept(f.op, false, logical, {owner, owner});
    return false;
}
