// Additional VB services with runtime type, state or byref arguments.
namespace basic_runtime {
namespace {
constexpr auto basic_space = "Microsoft.VisualBasic";
constexpr auto compiler_space = "Microsoft.VisualBasic.CompilerServices";
constexpr auto identity =
    "Microsoft.VisualBasic.Core, Version=15.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";

struct Member {
    std::string_view owner, method;
    Op op;
    char result;
    std::string_view args;
};
constexpr Member services[] = {
    {"Information", "Err", Op::Error, 'E', ""},
    {"Information", "Erl", Op::Line, 'I', ""},
    {"Conversion", "ErrorToString", Op::Message, 'S', ""},
    {"Conversion", "ErrorToString", Op::Message, 'S', "I"},
    {"ProjectData", "ClearProjectError", Op::Clear, 'V', ""},
    {"ProjectData", "SetProjectError", Op::Set, 'V', "X"},
    {"ProjectData", "SetProjectError", Op::Set, 'V', "XI"},
    {"ProjectData", "CreateProjectError", Op::Create, 'X', "I"},
    {"ErrObject", "GetException", Op::Get, 'X', ""},
    {"ErrObject", "Clear", Op::Clear, 'V', ""},
    {"ErrObject", "Raise", Op::Raise, 'V', "IOOOO"},
    {"ErrObject", "get_Erl", Op::Line, 'I', ""},
    {"ErrObject", "get_Number", Op::Number, 'I', ""},
    {"ErrObject", "set_Number", Op::Number, 'V', "I"},
    {"ErrObject", "get_Description", Op::Description, 'S', ""},
    {"ErrObject", "set_Description", Op::Description, 'V', "S"},
    {"ErrObject", "get_Source", Op::Source, 'S', ""},
    {"ErrObject", "set_Source", Op::Source, 'V', "S"},
    {"ErrObject", "get_HelpFile", Op::Help, 'S', ""},
    {"ErrObject", "set_HelpFile", Op::Help, 'V', "S"},
    {"ErrObject", "get_HelpContext", Op::HelpContext, 'I', ""},
    {"ErrObject", "set_HelpContext", Op::HelpContext, 'V', "I"},
    {"ObjectFlowControl", "CheckForSyncLockOnValueType", Op::Sync, 'V', "O"},
    {"ForLoopControl", "ForNextCheckR4", Op::NextFloat, 'B', "FFF"},
    {"ForLoopControl", "ForNextCheckR8", Op::NextDouble, 'B', "DDD"},
    {"ForLoopControl", "ForNextCheckDec", Op::NextDecimal, 'B', "MMM"},
    {"StringType", "MidStmtStr", Op::Mid, 'V', "RIIS"},
    {"Conversion", "Fix", Op::Fix, 'M', "M"},
    {"Conversion", "Int", Op::Floor, 'M', "M"},
    {"Conversion", "CTypeDynamic", Op::Change, 'O', "OT"},
    {"Conversions", "ChangeType", Op::Change, 'O', "OT"},
    {"Conversion", "CTypeDynamic", Op::Generic, 'G', "O"},
    {"Conversions", "ToGenericParameter", Op::Generic, 'G', "O"},
    {"VBMath", "Randomize", Op::Randomize, 'V', "D"},
    {"VBMath", "Rnd", Op::Random, 'F', ""},
    {"VBMath", "Rnd", Op::Random, 'F', "F"},
    {"ForLoopControl", "ForLoopInitObj", Op::LoopInit, 'B', "OOOOQQ"},
    {"ForLoopControl", "ForNextCheckObj", Op::LoopNext, 'B', "OOQ"},
    {"Utils", "CopyArray", Op::CopyArray, 'A', "AA"}
};

bool owner_matches(const Module& module, uint32_t row, std::string_view name) {
    const auto& t = module.tables;
    if (!row || row > t.count(1) || t.string(t.get(1, row, 1)) != name) return false;
    if (name == "ForLoopControl") {
        const auto enclosing = t.get(1, row, 0);
        return (enclosing & 3u) == 3 && t.string(t.get(1, row, 2)).empty() &&
               assembly_type_ref(module, enclosing >> 2, "ObjectFlowControl", compiler_space, identity);
    }
    const bool legacy = name == "ProjectData" || name == "ObjectFlowControl" ||
                        name == "StringType" || name == "Conversions" || name == "Utils";
    return assembly_type_ref(module, row, name, legacy ? compiler_space : basic_space, identity);
}

bool shape_type(const BindingRequest& request, Shape& shape, Type& type, char tag) {
    uint32_t token;
    switch (tag) {
    case 'V': return shape.take({1});
    case 'B': type = {Kind::I32}; return shape.take({2});
    case 'I': type = {Kind::I32}; return shape.take({8});
    case 'F': type = {Kind::F32}; return shape.take({12});
    case 'D': type = {Kind::F64}; return shape.take({13});
    case 'M': type = {Kind::Decimal}; return shape.take({0x11}) && shape.runtime("Decimal");
    case 'S': type = {Kind::String}; return shape.take({14});
    case 'Q':
        type = {Kind::ReferenceAddress, static_cast<uint32_t>(Kind::Object)};
        return shape.take({0x10, 0x1c});
    case 'A': type = {Kind::Array}; return shape.take({0x12}) && shape.runtime("Array");
    case 'R': type = {Kind::ReferenceAddress}; return shape.take({0x10, 14});
    case 'O': type = {Kind::Object}; return shape.take({0x1c});
    case 'T': type = {Kind::RuntimeType}; return shape.take({0x12}) && shape.runtime("Type");
    case 'E':
        type = {Kind::BasicError};
        return shape.take({0x12}) && shape.type_ref(token) && error_ref(request.module, token & 0xffffffu);
    case 'X':
        if (!shape.take({0x12}) || !shape.type_ref(token) ||
            !runtime_type(request.module, token & 0xffffffu, "Exception")) return false;
        type = {Kind::Exception, token};
        return true;
    case 'G':
        if (!shape.take({0x1e, 0})) return false;
        if (request.method_argument_tag == 28) type = {Kind::Object};
        else if (request.method_argument_tag >= 2 && request.method_argument_tag <= 14)
            type = vb::stack_type(request.method_argument_tag);
        else return false;
        return true;
    default: return false;
    }
}
}  // namespace

bool collection_ref(const Module& module, uint32_t row) {
    return assembly_type_ref(module, row, "Collection", basic_space, identity);
}

bool bind_collection(const BindingRequest& request, Call& result) {
    using Action = CollectionOp;
    struct Method {
        std::string_view name;
        Action op;
        char result;
        std::string_view args;
    };
    static constexpr Method api[] = {
        {".ctor", Action::Create, 'V', ""},
        {"Add", Action::Add, 'V', "OSOO"},
        {"Clear", Action::Clear, 'V', ""},
        {"Contains", Action::Contains, 'B', "S"},
        {"GetEnumerator", Action::Enumerate, 'N', ""},
        {"Remove", Action::RemoveIndex, 'V', "I"},
        {"Remove", Action::RemoveKey, 'V', "S"},
        {"get_Count", Action::Count, 'I', ""},
        {"get_Item", Action::Index, 'O', "I"},
        {"get_Item", Action::Object, 'O', "O"},
        {"get_Item", Action::Key, 'O', "S"}
    };
    for (const auto& member : api) {
        if (member.name != request.name) continue;
        auto shape = request.shape;
        if (!shape.take({0x20, static_cast<uint8_t>(member.args.size())})) continue;
        Signature signature{{}, {}, true};
        if (member.result == 'N') {
            if (!shape.take({0x12}) || !shape.runtime("IEnumerator", "System.Collections")) continue;
            signature.result = {Kind::ArrayEnumerator};
        } else if (!shape_type(request, shape, signature.result, member.result)) continue;
        for (auto tag : member.args) {
            Type type;
            if (!shape_type(request, shape, type, tag)) break;
            signature.parameters.push_back(type);
        }
        if (!shape.end() || signature.parameters.size() != member.args.size()) continue;
        result = {std::move(signature), {Kind::VbCollection}, request.token, Builtin::VbCollection,
                  static_cast<uint32_t>(member.op)};
        return true;
    }
    return false;
}

bool error_ref(const Module& module, uint32_t row) {
    return assembly_type_ref(module, row, "ErrObject", basic_space, identity);
}

bool bind(const BindingRequest& request, Call& result) {
    if ((request.parent & 7u) != 1 || request.forwarding_exception || request.int_comparer) return false;
    if (!request.instantiated && !request.method_arity && collection_ref(request.module, request.parent >> 3))
        return bind_collection(request, result);
    for (const auto& member : services) {
        if (member.method != request.name || !owner_matches(request.module, request.parent >> 3, member.owner))
            continue;
        const bool generic = member.op == Op::Generic;
        const bool instance = member.owner == "ErrObject";
        if (request.instantiated != generic || request.method_arity != (generic ? 1u : 0u)) continue;
        auto shape = request.shape;
        if (generic ? !shape.take({0x10, 1}) : !shape.take({static_cast<uint8_t>(instance ? 0x20 : 0)})) continue;
        Signature signature{{}, {}, instance};
        if (!shape.take({static_cast<uint8_t>(member.args.size())}) ||
            !shape_type(request, shape, signature.result, member.result)) continue;
        for (auto tag : member.args) {
            Type type;
            if (!shape_type(request, shape, type, tag)) break;
            signature.parameters.push_back(type);
        }
        if (!shape.end() || signature.parameters.size() != member.args.size()) continue;
        const auto id = static_cast<uint32_t>(member.op) | (generic ? request.method_argument_tag << 8 : 0u);
        result = {std::move(signature), instance ? Type{Kind::BasicError} : Type{}, request.token,
                  member.op < Op::Sync ? Builtin::BasicError : Builtin::BasicSpecial, id};
        return true;
    }
    return false;
}

Number convert(Storage& storage, StringPool& strings, Bytes& bytes, Chars& chars, DecimalValues& decimals,
               Number input, uint8_t tag, bool box_result) {
    if (tag == 28) return input;
    if (input.kind == Kind::Object && input.bits && !storage.type(static_cast<uint32_t>(input.bits)))
        throw StorageError{6, "System.InvalidCastException"};
    vb::Context context{storage, strings, bytes, chars, decimals};
    const auto value = context.unbox(input);
    if (box_result && value.tag == tag) return input;
    const auto cast = context.convert(value, tag);
    if (!box_result) return cast;
    return context.box({tag, cast.bits});
}

}  // namespace basic_runtime
