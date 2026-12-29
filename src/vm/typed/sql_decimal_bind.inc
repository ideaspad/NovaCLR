// SqlDecimal's precision and scale are retained in a separate value store.
enum class FixedOp : uint32_t {
    FromScalar = 512, ToScalar, Value, Precision, Scale, Positive, Words, Bytes,
    Abs, Sign, Round, Truncate, Floor, Ceiling, Adjust, Convert, Power, DoubleValue
};

inline bool bind_fixed(const BindingRequest& request, Type owner, Call& result) {
    const Type native{Kind::Decimal}, blank{Kind::Void, 1};
    const Type i32 = native_type(Int), i64 = native_type(Long), f64 = native_type(Double);
    const Type byte = native_type(Byte), boolean = native_type(Boolean), words{Kind::Array};
    const auto name = request.name;
    const auto accept = [&](auto op, bool instance, Type out, std::initializer_list<Type> parameters) {
        auto shape = request.shape;
        const auto take = [&](Type type) {
            if (type.kind == Kind::Array) return shape.take({0x1d, 8});
            if (type.kind == Kind::ByteArray) return shape.take({0x1d, 5});
            return value_signature(shape, type);
        };
        if (!shape.take({static_cast<uint8_t>(instance ? 0x20 : 0), static_cast<uint8_t>(parameters.size())}) ||
            !take(out)) return false;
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
    if (owner != fixed_type) {
        if (name == "ToSqlDecimal") return accept(FixedOp::FromScalar, true, fixed_type, {});
        const bool widen = owner.token == Single || owner.token == Double;
        return name == (widen ? "op_Implicit" : "op_Explicit") &&
               accept(FixedOp::ToScalar, false, owner, {fixed_type});
    }
    if (name == ".ctor")
        return accept(Member::Constructor, true, blank, {i32}) ||
               accept(Member::Constructor, true, blank, {i64}) ||
               accept(Member::Constructor, true, blank, {f64}) ||
               accept(Member::Constructor, true, blank, {native}) ||
               accept(Member::Constructor, true, blank, {byte, byte, boolean, words}) ||
               accept(Member::Constructor, true, blank, {byte, byte, boolean, i32, i32, i32, i32});
    if (name == "op_Implicit" || name == "op_Explicit") {
        const bool widen = name == "op_Implicit";
        if (widen && (accept(FixedOp::FromScalar, false, owner, {i64}) ||
                      accept(FixedOp::FromScalar, false, owner, {native}) ||
                      accept(FixedOp::FromScalar, false, owner, {money_type}))) return true;
        if (!widen && (accept(FixedOp::FromScalar, false, owner, {f64}) ||
                       accept(FixedOp::FromScalar, false, owner, {text_type}) ||
                       accept(FixedOp::Value, false, native, {owner}))) return true;
        for (const auto scalar : scalars)
            if (widen == (scalar.code != Boolean && scalar.code < Single) &&
                accept(FixedOp::FromScalar, false, owner, {{Kind::SqlScalar, scalar.code}})) return true;
        return false;
    }
    if (name == "get_Data") return accept(FixedOp::Words, true, words, {});
    if (name == "get_BinData") return accept(FixedOp::Bytes, true, {Kind::ByteArray}, {});
    if (name == "get_IsNull") return accept(Member::IsNull, true, boolean, {});
    if (name == "get_Precision") return accept(FixedOp::Precision, true, byte, {});
    if (name == "get_Scale") return accept(FixedOp::Scale, true, byte, {});
    if (name == "get_IsPositive") return accept(FixedOp::Positive, true, boolean, {});
    if (name == "get_Value") return accept(FixedOp::Value, true, native, {});
    if (name == "ToDouble") return accept(FixedOp::DoubleValue, true, f64, {});
    if (name == "ToSqlMoney") return accept(FixedOp::ToScalar, true, money_type, {});
    if (name == "ToSqlString") return accept(FixedOp::ToScalar, true, text_type, {});
    for (auto scalar : scalars) {
        if (name.substr(0, 2) == "To" && name.substr(2) == scalar.name)
            return accept(FixedOp::ToScalar, true, {Kind::SqlScalar, scalar.code}, {});
    }
    if (name == "CompareTo") return accept(Member::Compare, true, i32, {owner});
    if (name == "Equals" && accept(Member::Equals, true, boolean, {owner})) return true;
    if (name == "Parse") return accept(Member::Parse, false, owner, {{Kind::String, 14}});
    if (name == "Sign") return accept(FixedOp::Sign, false, {Kind::SqlScalar, Int}, {owner});
    if (name == "Abs") return accept(FixedOp::Abs, false, owner, {owner});
    if (name == "Round") return accept(FixedOp::Round, false, owner, {owner, i32});
    if (name == "Truncate") return accept(FixedOp::Truncate, false, owner, {owner, i32});
    if (name == "Floor") return accept(FixedOp::Floor, false, owner, {owner});
    if (name == "Ceiling") return accept(FixedOp::Ceiling, false, owner, {owner});
    if (name == "AdjustScale") return accept(FixedOp::Adjust, false, owner, {owner, i32, boolean});
    if (name == "ConvertToPrecScale") return accept(FixedOp::Convert, false, owner, {owner, i32, i32});
    if (name == "Power") return accept(FixedOp::Power, false, owner, {owner, f64});
    if (name == "op_UnaryNegation") return accept(Op::Negate, false, owner, {owner});
    for (const auto& f : functions) {
        if (name == f.name && f.integral && f.op >= Op::Equal && f.op <= Op::Div)
            return accept(f.op, false, f.op <= Op::GreaterEqual ? Type{Kind::SqlScalar, Boolean} : owner,
                          {owner, owner});
    }
    return false;
}
