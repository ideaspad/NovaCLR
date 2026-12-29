// Bind the four public roots and their private callees in the same
// authenticated image as the allocation wrapper and the move program.
Program::Program(const Module& core) : slice_source(&core) {
    const Binding bind(core);
    const auto& t = bind.tables;
    const auto add = [&](Id id, Contract c) { define(bind, id, std::move(c)); };
    string_type = bind.owner(text);
    require(t.get(2, string_type & mask, 0) == 0x102101 &&
            t.get(2, string_type & mask, 3) == ((bind.owner("System.Object") & mask) << 2) &&
            core.classes.at(string_type).sealed && !core.classes.at(string_type).generic,
            "invalid slice string type");
    const auto value_base = (bind.owner("System.ValueType") & mask) << 2;
    for (const auto* owner : {writable, runtime_handle, type_handle, method_table, "System.Int32", "System.Char"}) {
        const auto token = bind.owner(owner);
        require(t.get(2, token & mask, 3) == value_base && core.classes.at(token).sealed,
                "wrong string construction value type");
    }
    require(t.get(2, bind.owner(writable) & mask, 0) == 0x100109, "wrong mutable span flags");
    bind.pair_layout(writable, bind.field(writable, "_reference", 0x23, {6, 0x10, 0x13, 0}),
                     bind.field(writable, "_length", 0x21, {6, 8}));
    const auto runtime_type = bind.owner(runtime_class);
    const auto info = bind.owner("System.Reflection.TypeInfo");
    require(core.classes.at(runtime_type).sealed && t.get(2, runtime_type & mask, 3) == ((info & mask) << 2) &&
            t.get(2, info & mask, 3) == ((bind.owner(type) & mask) << 2), "invalid string handle hierarchy");
    add(Id::Length, {text, "get_Length", 0x886, 0, {0x20, 0, 8}, K::Int, {K::Text}});
    const Bytes one{0x20, 1, 14, 8};
    const Bytes two{0x20, 2, 14, 8, 8};
    const Shape from{K::Text, K::Int};
    const Shape range{K::Text, K::Int, K::Int};
    add(Id::Substring, {text, "Substring", 0x86, 0, one, K::Text, from, {7, 1, 8}, {K::Int}});
    add(Id::SubstringRange, {text, "Substring", 0x86, 0, two, K::Text, range});
    add(Id::Remove, {text, "Remove", 0x86, 0, one, K::Text, from});
    add(Id::RemoveRange, {text, "Remove", 0x86, 0, two, K::Text, range, {7, 2, 8, 8}, {K::Int, K::Int}});
    add(Id::InternalSubstring, {text, "InternalSubString", 0x81, 0, two, K::Text, range,
                                {7, 1, 0x19}, {K::Native}});
    add(Id::ThrowSubstring, {text, "ThrowSubstringArgumentOutOfRange", 0x81, 0, {0x20, 2, 1, 8, 8},
                             K::Void, range});
    const Bytes pad_char{0x20, 2, 14, 8, 3};
    const Bytes pad_locals = bind.span_signature({7, 3, 8, 8}, 1, 3, writable);
    const Shape pad_types{K::Int, K::Int, K::Writable};
    add(Id::PadLeft, {text, "PadLeft", 0x86, 0, one, K::Text, from});
    add(Id::PadLeftChar, {text, "PadLeft", 0x86, 0, pad_char, K::Text, range, pad_locals, pad_types});
    add(Id::PadRight, {text, "PadRight", 0x86, 0, one, K::Text, from});
    add(Id::PadRightChar, {text, "PadRight", 0x86, 0, pad_char, K::Text, range, pad_locals, pad_types});
    add(Id::WriteCtor, {writable, ".ctor", 0x1883, 0x100, {0x20, 2, 1, 0x10, 0x13, 0, 8},
                        K::Void, {K::Self, K::CharRef, K::Int}});
    add(Id::WriteFill, {writable, "Fill", 0x86, 0x100, {0x20, 1, 1, 0x13, 0}, K::Void, {K::WriteRef, K::Int}});
    add(Id::SpanFill, {"System.SpanHelpers", "Fill", 0x96, 0, {0x10, 1, 3, 1, 0x10, 0x1e, 0, 0x19, 0x1e, 0},
                       K::Void, {K::CharRef, K::Native, K::Int},
                       bind.typed({7, 7, 0x19, 0x15, 0x11}, "System.Numerics.Vector`1",
                                  {1, 5, 0x10, 5, 0x19, 0x19, 0x19, 0x19}),
                       {K::Native, K::Void, K::Void, K::Void, K::Void, K::Void, K::Native}});
    add(Id::VectorAccelerated, {"System.Numerics.Vector", "get_IsHardwareAccelerated", 0x896, 0, {0, 0, 2},
                                K::Int, {}});
#include "vm/typed/linked_string_memory.inc"

    const auto error = "System.ArgumentOutOfRangeException";
    const Bytes negative{0x10, 1, 2, 1, 0x1e, 0, 14};
    const Bytes greater{0x10, 1, 3, 1, 0x1e, 0, 0x1e, 0, 14};
    const Shape unary{K::Int, K::Text};
    const Shape binary{K::Int, K::Int, K::Text};
    add(Id::NegativeInt, {error, "ThrowIfNegative", 0x96, 0, negative, K::Void, unary});
    add(Id::GreaterInt, {error, "ThrowIfGreaterThan", 0x96, 0, greater, K::Void, binary});
    add(Id::ThrowNegativeInt, {error, "ThrowNegative", 0x91, 0, negative, K::Void, unary});
    add(Id::ThrowGreaterInt, {error, "ThrowGreater", 0x91, 0, greater, K::Void, binary});
    add(Id::SignSlot, {"System.Numerics.INumberBase`1", "IsNegative", 0x4d6, 0,
                       {0, 1, 2, 0x13, 0}, K::Int, {K::Int}});
    add(Id::SignInt, {"System.Int32", "IsNegative", 0x96, 0, {0, 1, 2, 8}, K::Int, {K::Int}});
    add(Id::CompareSlot, {"System.IComparable`1", "CompareTo", 0x5c6, 0,
                          {0x20, 1, 8, 0x13, 0}, K::Int, {K::IntRef, K::Int}});
    add(Id::CompareInt, {"System.Int32", "CompareTo", 0x1e6, 0,
                         {0x20, 1, 8, 8}, K::Int, {K::IntRef, K::Int}});

    const auto message = [&](Id id, const char* name) {
        add(id, {"System.SR", name, 0x893, 0, {0, 0, 14}, K::Text, {}});
    };
    message(Id::StartError, "get_ArgumentOutOfRange_StartIndex");
    message(Id::StartTooLarge, "get_ArgumentOutOfRange_StartIndexLargerThanLength");
    message(Id::IndexLength, "get_ArgumentOutOfRange_IndexLength");
    message(Id::NegativeError, "get_ArgumentOutOfRange_Generic_MustBeNonNegative");
    message(Id::GreaterError, "get_ArgumentOutOfRange_Generic_MustBeLessOrEqual");
    // Keep the linked scalar interpreter's existing resource, format and
    // exception projections visible as services, outside managed IL counts.
    add(Id::Resource, {"System.SR", "GetResourceString", 0x93, 0, {0, 1, 14, 14}, K::Text, {K::Text}});
    add(Id::FormatTwo, {"System.SR", "Format", 0x93, 0, {0, 3, 14, 14, 28, 28},
                        K::Text, {K::Text, K::Text, K::BoxInt}});
    add(Id::FormatThree, {"System.SR", "Format", 0x93, 0, {0, 4, 14, 14, 28, 28, 28},
                          K::Text, {K::Text, K::Text, K::BoxInt, K::BoxInt}});
    add(Id::RangeCtor, {error, ".ctor", 0x1886, 0, {0x20, 2, 1, 14, 14},
                        K::RangeError, {K::Text, K::Text}});
    add(Id::ActualRangeCtor, {error, ".ctor", 0x1886, 0, {0x20, 3, 1, 14, 28, 14},
                              K::RangeError, {K::Text, K::BoxInt, K::Text}});
    metadata::TypeNode actual;
    actual.kind = metadata::ElementType::I4;
    for (const auto id : {Id::NegativeInt, Id::GreaterInt, Id::ThrowNegativeInt, Id::ThrowGreaterInt}) {
        metadata::validate_generic_method_constraints(core.pe, t, at(id).function.method->token, {}, {actual});
    }
    validate(bind, 0, 0, {});
}

Id Program::resolve_slice(const Binding& bind, Id caller, const Instruction& ins) const {
    const auto token = ins.operand;
    const auto row = token & mask;
    const auto& t = bind.tables;
    if (ins.constraint) {
        const bool compare = caller == Id::GreaterInt;
        const auto& slot = at(compare ? Id::CompareSlot : Id::SignSlot).contract;
        require((compare || caller == Id::NegativeInt) && token >> 24 == 10 &&
                ins.op == (compare ? 0x6fu : 0x28u), "invalid closed Int32 call");
        const auto owner = t.get(10, row, 0);
        require((owner & 7u) == 4 &&
                bind.matches(27, owner >> 3, 0, bind.typed({0x15, 0x12}, slot.owner, {1, 0x1e, 0})) &&
                t.string(t.get(10, row, 1)) == slot.name && bind.matches(10, row, 2, slot.signature),
                "invalid constrained Int32 slot");
        const auto& core = bind.core;
        metadata::TypeNode actual;
        actual.kind = metadata::ElementType::I4;
        auto declaration = metadata::close_method_spec(core.pe, t, token, {}, {actual});
        const auto* method = at(compare ? Id::CompareSlot : Id::SignSlot).function.method;
        require(declaration.origin.mvid == core.image.mvid && declaration.origin.token == token &&
                declaration.referenced_type == declaration.declaring_type && declaration.method_token == method->token &&
                declaration.arguments.empty() && declaration.declaring_arguments.size() == 1 &&
                declaration.declaring_arguments.front().kind == actual.kind, "wrong closed integer declaration");
        if (!compare) {
            declaration.target_mvid = core.image.mvid;
            declaration.target_assembly = core.image.assembly_identity;
            const auto target = static_interface_target(core, declaration, actual.kind);
            require(target.image == &core.image && target.method == at(Id::SignInt).function.method &&
                    target.arguments.empty(), "wrong closed integer sign implementation");
            return Id::SignInt;
        }

        // Int32.CompareTo(Int32) is an implicit IComparable<int> slot.
        // An explicit MethodImpl would change dispatch and must be rejected.
        const auto integer = bind.owner("System.Int32") & mask;
        const auto iface = bind.typed({0x15, 0x12}, slot.owner, {1, 8});
        uint32_t implementations = 0;
        for (uint32_t i = 1; i <= t.count(9); ++i) {
            if (t.get(9, i, 0) != integer) continue;
            const auto coded = t.get(9, i, 1);
            if ((coded & 3u) == 2 && bind.matches(27, coded >> 2, 0, iface)) ++implementations;
        }
        require(implementations == 1, "invalid integer comparison interface");
        for (uint32_t i = 1; i <= t.count(25); ++i) {
            if (t.get(25, i, 0) != integer) continue;
            const auto coded = t.get(25, i, 2);
            require((coded & 1u) ? t.string(t.get(10, coded >> 1, 1)) != slot.name :
                    (coded >> 1) != (method->token & mask), "unexpected integer comparison override");
        }
        return Id::CompareInt;
    }

    Id id = Id::Count;
    if (token >> 24 == 6) {
        for (const auto target : {Id::Length, Id::SubstringRange, Id::InternalSubstring, Id::ThrowSubstring,
                                  Id::PadLeftChar, Id::PadRightChar, Id::VectorAccelerated,
                                  Id::Allocate, Id::RangeCtor, Id::ActualRangeCtor, Id::StartError, Id::StartTooLarge,
                                  Id::IndexLength, Id::NegativeError, Id::GreaterError, Id::Resource, Id::FormatTwo,
                                  Id::FormatThree}) {
            if (at(target).function.method->token == token) id = target;
        }
    } else if (token >> 24 == 10) {
        const auto member = t.string(t.get(10, row, 1));
        for (const auto candidate : {Id::WriteCtor, Id::WriteFill}) {
            const auto& c = at(candidate).contract;
            if (member != c.name || !bind.matches(10, row, 2, c.signature)) continue;
            const auto coded = t.get(10, row, 0);
            if ((coded & 7u) != 4 || !bind.matches(27, coded >> 3, 0,
                    bind.span_signature({}, 1, 3, writable))) continue;
            require(id == Id::Count, "ambiguous string span dependency");
            id = candidate;
        }
    } else if (token >> 24 == 43) {
        const auto spec = [&](Id target, const Bytes& sig) {
            const auto method = at(target).function.method->token;
            if (t.get(43, row, 0) == ((method & mask) << 1) && bind.matches(43, row, 1, sig)) id = target;
        };
        spec(Id::NegativeInt, {10, 1, 8});
        spec(Id::GreaterInt, {10, 1, 8});
        spec(Id::ThrowNegativeInt, {10, 1, 0x1e, 0});
        spec(Id::ThrowGreaterInt, {10, 1, 0x1e, 0});
        spec(Id::AddNative, caller == Id::SpanFill ? Bytes{10, 1, 0x1e, 0} : Bytes{10, 1, 3});
        spec(Id::AddInt, {10, 1, 3});
        spec(Id::BufferMove, {10, 1, 3});
        spec(Id::SpanFill, {10, 1, 0x13, 0});
        spec(Id::Contains, {10, 1, 0x1e, 0});
    }
    const bool permitted =
        ((caller == Id::Substring || caller == Id::SubstringRange) &&
            (id == Id::Length || id == Id::ThrowSubstring || id == Id::InternalSubstring)) ||
        (caller == Id::Remove && (id == Id::Length || id == Id::SubstringRange || id == Id::StartError ||
                                   id == Id::StartTooLarge || id == Id::RangeCtor)) ||
        (caller == Id::RemoveRange && (id == Id::Length || id == Id::Allocate || id == Id::AddInt ||
                                       id == Id::BufferMove || id == Id::NegativeInt || id == Id::GreaterInt)) ||
        (caller == Id::InternalSubstring && (id == Id::Allocate || id == Id::AddNative || id == Id::BufferMove)) ||
        (caller == Id::ThrowSubstring && (id == Id::Length || id == Id::NegativeInt || id == Id::StartTooLarge ||
                                          id == Id::IndexLength || id == Id::RangeCtor)) ||
        (caller == Id::PadLeft && id == Id::PadLeftChar) ||
        (caller == Id::PadRight && id == Id::PadRightChar) ||
        ((caller == Id::PadLeftChar || caller == Id::PadRightChar) &&
            (id == Id::NegativeInt || id == Id::Length || id == Id::Allocate ||
             id == Id::WriteCtor || id == Id::WriteFill || id == Id::AddInt || id == Id::BufferMove)) ||
        (caller == Id::WriteFill && id == Id::SpanFill) ||
        (caller == Id::SpanFill && (id == Id::Contains || id == Id::VectorAccelerated || id == Id::AddNative)) ||
        (caller == Id::NegativeInt && id == Id::ThrowNegativeInt) ||
        (caller == Id::GreaterInt && id == Id::ThrowGreaterInt) ||
        (caller == Id::ThrowNegativeInt && (id == Id::NegativeError || id == Id::FormatTwo || id == Id::ActualRangeCtor)) ||
        (caller == Id::ThrowGreaterInt && (id == Id::GreaterError || id == Id::FormatThree || id == Id::ActualRangeCtor)) ||
        (caller >= Id::StartError && caller <= Id::GreaterError && id == Id::Resource);
    const bool ctor = id == Id::RangeCtor || id == Id::ActualRangeCtor || id == Id::WriteCtor;
    require(permitted && ins.op == (ctor ? 0x73u : 0x28u), "unsupported string slice call edge");
    return id;
}
