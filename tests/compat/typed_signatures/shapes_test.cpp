#include "novaclr.h"
#include "vm/typed/array_bind.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/generic.h"
#include "vm/typed/dynamic_bind.h"
#include "vm/typed/literal_catalog.h"
#include "vm/typed/memory_manager.h"
#include "vm/typed/mixed_tuple.h"
#include "vm/typed/observer.h"
#include "vm/typed/strings.h"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

using namespace novaclr::vm::typed;
namespace md = novaclr::metadata;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)

template<class Operation>
size_t rejects(int32_t status, Operation op, std::string_view name = {}) {
    try {
        op();
    } catch (const md::ParseError& error) {
        if (error.status == status) return error.offset;
        throw;
    }
    if (!name.empty()) throw std::runtime_error("missing rejection for " + std::string(name));
    throw std::runtime_error("missing rejection");
}

std::string slot(const Module& module, Type value) {
    switch (value.kind) {
    case Kind::Void: return "Void";
    case Kind::I32: return "I32";
    case Kind::I64: return "I64";
    case Kind::F32: return "F32";
    case Kind::F64: return "F64";
    case Kind::Exception:
        CHECK((value.token >> 24) == 1);
        return std::string(module.tables.string(module.tables.get(1, value.token & 0xffffffu, 1)));
    case Kind::Struct: return "S" + std::to_string(value.token);
    case Kind::StructAddress: return "A" + std::to_string(value.token);
    default: throw std::runtime_error("unexpected type in reflection comparison");
    }
}

uint32_t find(const Module& module, std::string_view name) {
    for (uint32_t row = 1; row <= module.tables.count(2); ++row) {
        if (module.tables.string(module.tables.get(2, row, 1)) == name) return 0x02000000u | row;
    }
    throw std::runtime_error("missing test type");
}

void check_namespace(const Module& module, const Signature& signature) {
    const auto target = signature.parameters.at(0);
    CHECK(module.assignable(signature.result, target));
    CHECK(!module.assignable(target, signature.result));

    // Copying the namespace of System.Exception cannot authorize a type
    // from another namespace in the same facade.
    const auto& tables = module.tables;
    const auto row = target.token & 0xffffffu;
    const auto ns = tables.offset(1, row, 2);
    const auto source = tables.offset(1, signature.result.token & 0xffffffu, 2);
    auto bytes = module.image.bytes;
    for (size_t i = 0; i < ns - tables.offset(1, row, 1); ++i) bytes.at(ns + i) = bytes.at(source + i);
    const auto changed = md::parse_image(bytes.data(), bytes.size());
    rejects(5, [&] { Module(changed).type(target.token); });
}

void compare(const Module& module, std::istream& reference) {
    uint32_t methods = 0, fields = 0;
    std::string line;
    while (std::getline(reference, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::istringstream row(line);
        char kind = 0;
        uint32_t token = 0;
        CHECK(row >> kind >> token);
        std::ostringstream actual;
        actual << kind << ' ' << token << ' ' << module.owners.at(token);
        if (kind == 'F') {
            const auto field = module.field(token);
            CHECK(!field.is_static && field.owner == module.owners.at(token));
            actual << ' ' << slot(module, field.type) << ' ' << field.read_only;
            ++fields;
        } else {
            CHECK(kind == 'M');
            const auto signature = module.signature(token);
            actual << ' ' << signature.instance << ' ' << slot(module, signature.result);
            for (const auto parameter : signature.parameters) actual << ' ' << slot(module, parameter);
            actual << " locals";
            const auto& method = module.image.methods.at((token & 0xffffffu) - 1);
            if (method.name == "Widen" || method.name == "Wrapped") check_namespace(module, signature);
            if (method.name == "Disposed" || method.name == "Missing") {
                CHECK(module.assignable(signature.result, signature.parameters.at(0)));
                CHECK(!module.assignable(signature.parameters.at(0), signature.result));
            }
            for (const auto local : module.locals(method)) actual << ' ' << slot(module, local);
            ++methods;
        }
        if (line != actual.str()) throw std::runtime_error(line + " differs from " + actual.str());
    }
    CHECK(reference.eof() && fields == 7 && methods == 15);
}

void check_native_integers(const Module& module) {
    const auto limits = find(module, "NativeLimits");
    const auto& tables = module.tables;
    unsigned rejected = 0, checked = 0, addresses = 0;
    for (const auto& entry : module.owners) {
        if (entry.second != limits) continue;
        const auto token = entry.first;
        if ((token >> 24) == 4) {
            rejects(5, [&] { module.field(token); });
        } else if (module.image.methods.at((token & 0xffffffu) - 1).name == "Address") {
            // Decoding a native reference does not authorize its escape.
            const auto sig = module.signature(token);
            const auto carrier = sizeof(void*) == 4 ? Kind::ByRef : Kind::NativeAddress;
            const Type expected{carrier, static_cast<uint32_t>(md::ElementType::NativeUInt)};
            CHECK(!sig.instance && sig.result == expected && sig.parameters == std::vector<Type>{expected});
            const auto blob = tables.blob(tables.get(6, token & 0xffffffu, 4));
            auto bytes = module.image.bytes;
            CHECK(blob.size == 6 && bytes.at(blob.offset + 5) == 0x19);
            bytes.at(blob.offset + 5) = 0x18; // ref nint parameter, ref nuint result.
            const auto other = md::parse_image(bytes.data(), bytes.size());
            const auto signed_arg = Module(other).signature(token);
            const Type signed_type{carrier, static_cast<uint32_t>(md::ElementType::NativeInt)};
            CHECK(signed_arg.result == expected && signed_arg.parameters == std::vector<Type>{signed_type});
            CHECK(signed_arg.parameters.front() != signed_arg.result);
            // A direct static parameter may borrow a string field. Its
            // address has no native integer carrier and cannot be returned.
            bytes.at(blob.offset + 5) = 0x0e;
            const auto text_image = md::parse_image(bytes.data(), bytes.size());
            const auto text_arg = Module(text_image).signature(token);
            const Type text_type{Kind::StructReferenceAddress, 0x0e};
            CHECK(!text_arg.instance && text_arg.result == expected &&
                  text_arg.parameters == std::vector<Type>{text_type});
            CHECK(bytes.at(blob.offset + 3) == 0x19);
            bytes.at(blob.offset + 5) = 0x19;
            bytes.at(blob.offset + 3) = 0x0e; // ref nuint parameter, ref string result.
            const auto invalid = md::parse_image(bytes.data(), bytes.size());
            rejects(5, [&] { Module(invalid).signature(token); });
            ++addresses;
        } else {
            rejects(5, [&] { module.signature(token); });
        }
        ++rejected;
    }
    for (uint32_t row = 1; row <= tables.count(1); ++row) {
        const auto name = tables.string(tables.get(1, row, 1));
        if (name != "IntPtr" && name != "UIntPtr") continue;
        const auto token = 0x01000000u | row;
        CHECK(module.type(token) == Type{sizeof(void*) == 4 ? Kind::I32 : Kind::I64});
        const auto assembly = tables.get(1, row, 0) >> 2;
        const auto key = tables.blob(tables.get(35, assembly, 5));
        CHECK(key.size == 8);
        auto bytes = module.image.bytes;
        bytes.at(key.offset) ^= 1;
        const auto other = md::parse_image(bytes.data(), bytes.size());
        rejects(5, [&] { Module(other).type(token); });
        ++checked;
    }
    CHECK(checked == 2 && rejected == 5 && addresses == 1);
}

void check_local_references(const Module& module) {
    const auto owner = find(module, "LocalReferences");
    unsigned checked = 0;
    for (const auto& entry : module.owners) {
        if (entry.second != owner) continue;
        const auto token = entry.first;
        if ((token >> 24) == 4) {
            rejects(5, [&] { module.field(token); });
        } else {
            const auto& method = module.image.methods.at((token & 0xffffffu) - 1);
            if (method.name == "Locals") {
                const auto locals = module.locals(method);
                CHECK(locals.size() == 5);
                CHECK(locals[0].kind == Kind::Attribute && locals[1].kind == Kind::Attribute);
                CHECK((locals[2] == Type{Kind::Tuple, 1} && locals[3] == Type{Kind::Tuple, 7}));
                CHECK((locals[4] == Type{Kind::Tuple, 8}));
                for (const auto local : locals) {
                    CHECK(module.assignable(local, {Kind::Null}));
                    CHECK(!module.assignable({Kind::Object}, local));
                    CHECK(module.assignable(local, local));
                }
                CHECK(!module.assignable(locals[0], locals[1]));
                CHECK(!module.assignable(locals[2], locals[3]));
                CHECK(!module.assignable(locals[3], locals[4]));
            } else if (method.name == "LongTuples") {
                CHECK((module.locals(method) == std::vector<Type>{{Kind::Tuple, 9}, {Kind::ValueTuple, 21}}));
            } else if (method.name == "Slots") {
                const auto locals = module.locals(method);
                CHECK(locals.size() == 2);
                CHECK((locals[0] == Type{Kind::I32, 3}));
                CHECK(locals[1] == Type{Kind::TypedRef});
            } else if (method.name == "CharEscape") {
                const auto sig = module.signature(token);
                const Type character{Kind::I32, 3};
                CHECK(!sig.instance && sig.result == character && sig.parameters == std::vector<Type>{character});
            } else if (method.name == "Mixed" || method.name == "TooMany" || method.name == "MixedRest") {
                rejects(5, [&] { module.locals(method); });
            } else {
                rejects(5, [&] { module.signature(token); });
            }
        }
        ++checked;
    }
    CHECK(checked == 12);
}

void check_mixed_fields(Type slot, Kind first, Kind second) {
    CHECK(slot.kind == Kind::ValueTuple && slot.token <= 0xff);
    const auto tag = static_cast<uint8_t>(slot.token);
    CHECK(mixed_field(tag, 0) == Type{first} && mixed_field(tag, 1) == Type{second});
}

// Keep the fixture names for existing DLLs. These two previously unsupported
// locals require exact element identity, even when their widths match.
void check_element_identity(const Module& module, const Method& method) {
    const auto slots = module.locals(method);
    CHECK(slots.size() == 1);
    const auto blob = module.tables.blob(module.tables.get(17, method.local_signature & 0xffffffu, 0));
    auto bytes = module.image.bytes;
    CHECK(blob.size >= 7 && bytes.at(blob.offset + 2) == 0x15 && bytes.at(blob.offset + 3) == 0x11);
    const auto last = blob.offset + blob.size - 1;
    const auto index = (method.token & 0xffffffu) - 1;
    const auto projected = [&] {
        const auto image = md::parse_image(bytes.data(), bytes.size());
        const auto changed = Module(image).locals(image.methods.at(index));
        CHECK(changed.size() == 1);
        return changed.front();
    };
    Type other;
    if (method.name == "WrongTuple") {
        CHECK(bytes.at(last - 2) == 2 && bytes.at(last - 1) == 8 && bytes.at(last) == 10);
        check_mixed_fields(slots[0], Kind::I32, Kind::I64);
        std::swap(bytes.at(last - 1), bytes.at(last));
        other = projected();
        check_mixed_fields(other, Kind::I64, Kind::I32);
        bytes.at(last - 1) = 8;
        bytes.at(last) = 0x0d; // (int, double) has no mixed integer tuple layout.
    } else {
        CHECK(method.name == "WrongSpan" && bytes.at(last - 1) == 1 && bytes.at(last) == 4);
        CHECK((slots[0] == Type{Kind::NumericSpan, 4}));
        bytes.at(last) = 5;
        other = projected();
        CHECK(other == Type{Kind::ByteSpan});
        bytes.at(last) = 0x19; // Span<nuint> must not reuse an integer span layout.
    }
    CHECK(!module.assignable(slots[0], other) && !module.assignable(other, slots[0]));
    rejects(5, projected, method.name);
    CHECK(module.locals(method) == slots);
}

void check_extended_slots(const Module& module) {
    const auto owner = find(module, "ExtendedSlots");
    auto named = [&](std::string_view name, Kind kind) {
        for (uint32_t row = 1; row <= module.tables.count(1); ++row) {
            if (module.tables.string(module.tables.get(1, row, 1)) != name) continue;
            const auto token = 0x01000000u | row;
            const Type projected = module.type(token);
            CHECK(projected.kind == kind);
            if (kind == Kind::AppDomain) CHECK(projected.token == token);
            const auto assembly = module.tables.get(1, row, 0) >> 2;
            const auto key = module.tables.blob(module.tables.get(35, assembly, 5));
            CHECK(key.size == 8);
            auto bytes = module.image.bytes;
            bytes.at(key.offset) ^= 1;
            const auto changed = md::parse_image(bytes.data(), bytes.size());
            rejects(5, [&] { Module(changed).type(token); });
            return projected;
        }
        throw std::runtime_error("missing framework type");
    };
    const auto builder = named("StringBuilder", Kind::Builder);
    const auto rune = named("Rune", Kind::Rune);
    const auto field = named("FieldInfo", Kind::FieldInfo);
    const auto domain = named("AppDomain", Kind::AppDomain);
    const auto setup = named("AppDomainSetup", Kind::AppDomain);
    CHECK(domain != setup && !module.assignable(domain, setup) && !module.assignable(setup, domain));
    const std::vector<Type> expected{builder, rune, {Kind::Segment}, {Kind::ValueTuple},
        {Kind::ValueTuple, 2}, {Kind::ValueTuple, 8}, field, {Kind::FieldInfoArray}, domain, setup,
        {Kind::IndexValue}, {Kind::RangeValue}, {Kind::ByteArray}, {Kind::ByteSpan},
        {Kind::ReadOnlyByteSpan}, {Kind::ReadOnlyCharSpan}};
    for (const auto slot : expected) {
        const bool reference = slot == builder || slot == field || slot == setup || slot == domain ||
                               slot.kind == Kind::ByteArray || slot.kind == Kind::FieldInfoArray;
        CHECK(module.assignable(slot, {Kind::Null}) == reference);
        CHECK(!module.assignable({Kind::Object}, slot));
    }
    unsigned fields = 0, bad = 0, checked = 0, locals = 0, operands = 0;
    for (const auto& entry : module.owners) {
        if (entry.second != owner) continue;
        const auto token = entry.first;
        if ((token >> 24) == 4) {
            rejects(5, [&] { module.field(token); });
            ++fields;
            continue;
        }
        const auto& method = module.image.methods.at((token & 0xffffffu) - 1);
        if (method.name == "Locals") {
            const auto slots = module.locals(method);
            CHECK(slots.size() == expected.size() + 2);
            CHECK(std::equal(expected.begin(), expected.end(), slots.begin()));
            for (size_t i = expected.size(); i < slots.size(); ++i) {
                CHECK(slots[i].kind == Kind::Delegate && slots[i].token >> 24 == 27);
                CHECK(module.type(slots[i].token) == slots[i]);
            }
            CHECK(!module.assignable(slots.at(16), slots.at(17)));
            ++locals;
        } else if (method.name == "NarrowLocals") {
            const std::vector<Type> narrow{{Kind::I32, 2}, {Kind::I32, 6}, {Kind::I32, 7}, {Kind::I32, 9}};
            CHECK(module.locals(method) == narrow);
            ++locals;
        } else if (method.name == "WrongTuple" || method.name == "WrongSpan") {
            check_element_identity(module, method);
            ++locals;
            ++bad;
        } else if (method.name == "WrongSegment" || method.name == "WrongDelegate") {
            rejects(5, [&] { module.locals(method); }, method.name);
            ++bad;
        } else if (method.name == "Escape") {
            rejects(5, [&] { module.signature(token); });
            ++bad;
        } else if (method.name == "NarrowEscape") {
            const auto sig = module.signature(token);
            CHECK(!sig.instance && sig.result == Type{});
            CHECK((sig.parameters == std::vector<Type>{{Kind::I32, 6}, {Kind::I32, 7}, {Kind::I32, 2}}));
            ++checked;
        } else if (method.name.find("Type") != std::string::npos) {
            // The four expression-bodied typeof methods begin with ldtoken.
            const auto& bytes = module.image.bytes;
            CHECK(method.il_size >= 5 && bytes.at(method.il_offset) == 0xd0);
            uint32_t spec = 0;
            for (unsigned i = 0; i < 4; ++i) {
                spec |= uint32_t{bytes.at(method.il_offset + 1 + i)} << (i * 8);
            }
            CHECK((spec >> 24) == 27);
            const auto projected = module.type(spec);
            if (method.name == "SegmentType") {
                CHECK(projected == Type{Kind::Segment});
            } else if (method.name == "TupleType") {
                CHECK((projected == Type{Kind::ValueTuple, 8}));
            } else {
                CHECK((projected == Type{Kind::Delegate, spec}));
            }
            const auto blob = module.tables.blob(module.tables.get(27, spec & 0xffffffu, 0));
            auto altered = bytes;
            CHECK(blob.size && altered.at(blob.offset) == 0x15);
            altered.at(blob.offset + 1) ^= 3; // Swap CLASS and VALUETYPE without changing the owner.
            const auto invalid = md::parse_image(altered.data(), altered.size());
            rejects(5, [&] { Module(invalid).type(spec); });
            ++operands;
        } else {
            const auto signature = module.signature(token);
            if (method.name == "Builder") {
                CHECK(signature.result == builder && signature.parameters == std::vector<Type>{builder});
            } else if (method.name == "Rune") {
                CHECK(signature.result == rune && signature.parameters == std::vector<Type>{{Kind::RuneAddress}});
            } else if (method.name == "Segment") {
                CHECK(signature.result == Type{Kind::Segment} && signature.parameters.at(0) == signature.result);
            } else {
                CHECK(method.name == "Bytes" && signature.result == Type{Kind::ReadOnlyByteSpan});
                CHECK((signature.parameters == std::vector<Type>{{Kind::ByteArray}, {Kind::ByteSpan}}));
            }
            ++checked;
        }
    }
    CHECK(fields == 5 && bad == 5 && checked == 5 && locals == 4 && operands == 4);
    std::cout << "24 extended locals, 5 signatures, 4 type operands and 19 rejections OK\n";
}

// The fixture keeps its historical names. Reject an adjacent unsupported
// signature at the exact byte while retaining the accepted parameter's tag.
void check_parameter_boundary(const Module& module, const Method& method, bool instance) {
    const auto token = method.token;
    const auto range = module.tables.blob(module.tables.get(6, token & 0xffffffu, 4));
    const auto signature = module.signature(token);
    CHECK(signature.instance == instance && signature.result == Type{});
    auto bytes = module.image.bytes;
    Shape shape(module, range);
    if (instance) {
        CHECK((signature.parameters == std::vector<Type>{{Kind::ByRef, 2}}));
        CHECK(shape.end({0x20, 1, 1, 0x10, 2}));
        // void(ref bool) -> ref bool(bool). The instance parameter is legal,
        // but an instance return cannot export this pointer.
        bytes.at(range.offset + 2) = 0x10;
        bytes.at(range.offset + 3) = 2;
    } else {
        CHECK((signature.parameters == std::vector<Type>{{Kind::NumericSpan, 7}}));
        CHECK(shape.take({0, 1, 1, 0x15, 0x11}) && shape.runtime("Span`1") && shape.end({1, 7}));
        bytes.at(range.offset + range.size - 1) = 0x19; // Span<nuint>, same signature length.
    }
    const auto changed = md::parse_image(bytes.data(), bytes.size());
    const auto rejected_at = range.offset + (instance ? 3 : range.size - 1);
    CHECK(rejects(5, [&] { Module(changed).signature(token); }, method.name) == rejected_at);
    CHECK(module.signature(token).parameters == signature.parameters);
}

void check_buffers(const Module& module) {
    const auto owner = find(module, "BufferSlots");
    const std::vector<Type> buffers{{Kind::ObjectArray}, {Kind::StringArray}, {Kind::CharArray},
        {Kind::CharSpan}, {Kind::ReadOnlyCharSpan}, {Kind::NullableInt}, {Kind::Memory}, {Kind::ReadOnlyMemory}};
    const std::vector<Type> events{{Kind::ExceptionArray}, {Kind::ExceptionList}, {Kind::ExceptionDispatch},
        {Kind::ExceptionEvent}, {Kind::UnhandledEvent}, {Kind::AsyncResult}};
    for (size_t i = 0; i < buffers.size(); ++i) {
        CHECK(module.assignable(buffers[i], {Kind::Null}) == (i < 3));
        CHECK(!module.assignable({Kind::Object}, buffers[i]));
        for (size_t j = 0; j < buffers.size(); ++j) CHECK(module.assignable(buffers[i], buffers[j]) == (i == j));
    }
    for (auto event : events) {
        CHECK(module.assignable(event, {Kind::Null}));
        CHECK(!module.assignable({Kind::Object}, event));
    }
    unsigned rejected = 0, methods = 0, operands = 0, locals = 0;
    for (const auto& entry : module.owners) {
        if (entry.second != owner) continue;
        const auto token = entry.first;
        if (token >> 24 == 4) {
            const auto row = token & 0xffffffu;
            const auto field_name = module.tables.string(module.tables.get(4, row, 1));
            if (field_name == "ObjectField" || field_name == "StringField") {
                const bool objects = field_name == "ObjectField";
                const auto field = module.field(token);
                CHECK(field.owner == owner && field.is_static && !field.read_only &&
                      field.type == Type{objects ? Kind::ObjectArray : Kind::StringArray});
                // Substitute byte[] without changing either signature's length.
                const auto blob = module.tables.blob(module.tables.get(4, row, 2));
                auto changed = module.image;
                CHECK(blob.size == 3 && changed.bytes.at(blob.offset + 2) == (objects ? 0x1c : 0x0e));
                changed.bytes.at(blob.offset + 2) = 0x05;
                const Module other(changed);
                rejects(5, [&] { other.field(token); }, field_name);
            } else {
                rejects(5, [&] { module.field(token); }, field_name);
            }
            ++rejected;
            continue;
        }
        const auto& method = module.image.methods.at((token & 0xffffffu) - 1);
        const auto& name = method.name;
        if (name == "WrongChar") {
            check_parameter_boundary(module, method, false);
            ++methods;
            ++rejected;
        } else if (name.find("Wrong") == 0) {
            rejects(5, [&] { module.signature(token); });
            ++rejected;
        } else if (name == "InvalidPair") {
            rejects(5, [&] { module.locals(method); });
            ++rejected;
        } else if (method.local_count) {
            const auto slots = module.locals(method);
            if (name == "Locals") CHECK(slots == buffers);
            else if (name == "Events") CHECK(slots == events);
            else if (name == "Numbers") {
                CHECK((slots == std::vector<Type>{{Kind::NativePair, 0x18}, {Kind::NativePair, 0x19},
                    {Kind::Int128Bits}, {Kind::UInt128Bits}, {Kind::HalfBits}}));
            } else if (name == "Scopes") {
                CHECK(slots.size() == 14);
                const auto state = find(module, "State");
                CHECK((slots[0] == Type{Kind::I32, state} && slots[1] == Type{Kind::Array, state}));
                CHECK(!module.assignable({Kind::Object}, slots[1]));
                CHECK(!module.assignable({Kind::Array}, slots[1]));
                CHECK(slots[2].kind == Kind::AssemblyContext && slots[3].kind == Kind::AssemblyContext);
                CHECK(!module.assignable(slots[2], slots[3]) && !module.assignable(slots[3], slots[2]));
                CHECK(slots[4].kind == Kind::ReflectionScope);
                CHECK((slots[5] == Type{Kind::DynamicHandle, 4}));
                CHECK((slots[6] == Type{Kind::DynamicHandle, 1}));
                CHECK((slots[7] == Type{Kind::DynamicHandle, 3}));
                CHECK(!module.assignable(slots[6], slots[7]) && !module.assignable(slots[7], slots[6]));
                CHECK(slots[8] == number_provider && slots[8] != Type{Kind::InvariantCulture});
                CHECK(module.assignable(slots[8], {Kind::Null}) && !module.assignable(slots[8], {Kind::Object}));
                CHECK(slots[9] == Type{Kind::I32} && slots[10] == Type{Kind::I32});
                CHECK(slots[11].kind == Kind::Object && slots[12].kind == Kind::Delegate);
                for (size_t i : {2u, 3u, 4u, 11u, 12u}) {
                    CHECK((slots[i].token >> 24) == 1 && module.type(slots[i].token) == slots[i]);
                }
                CHECK(slots[13] == Type{Kind::DelegateEnumerator});
            } else {
                CHECK(name == "Handlers");
                CHECK((slots == std::vector<Type>{{Kind::Interpolated}, {Kind::AppendHandler}}));
            }
            locals += static_cast<unsigned>(slots.size());
        } else if (name.find("Type") != std::string::npos) {
            const auto& bytes = module.image.bytes;
            CHECK(method.il_size >= 5 && bytes.at(method.il_offset) == 0xd0);
            uint32_t spec = 0;
            for (unsigned i = 0; i < 4; ++i) spec |= uint32_t{bytes.at(method.il_offset + 1 + i)} << (i * 8);
            CHECK(spec >> 24 == 27);
            auto expected = Kind::Void;
            if (name == "NullableType") expected = Kind::NullableInt;
            if (name == "ReadOnlyType") expected = Kind::ReadOnlyMemory;
            if (name == "MemoryType") expected = Kind::Memory;
            if (name == "WriteCharsType") expected = Kind::CharSpan;
            if (name == "ReadCharsType") expected = Kind::ReadOnlyCharSpan;
            CHECK(expected != Kind::Void && module.type(spec) == Type{expected});
            const auto blob = module.tables.blob(module.tables.get(27, spec & 0xffffffu, 0));
            auto altered = bytes;
            CHECK(blob.size && altered.at(blob.offset) == 0x15);
            altered.at(blob.offset + blob.size - 1) = 9; // UInt32 must not alias Int32 or Char.
            if (name == "NullableType") {
                const auto optional = [](uint32_t tag) {
                    return tag == 2 ? Type{Kind::NullableBool} : Type{Kind::NullableNumeric, tag};
                };
                for (const auto tag : {2u, 3u, 4u, 5u, 6u, 7u, 9u}) {
                    altered.at(blob.offset + blob.size - 1) = static_cast<uint8_t>(tag);
                    const auto changed = md::parse_image(altered.data(), altered.size());
                    const auto actual = Module(changed).type(spec);
                    CHECK(actual == optional(tag));
                    CHECK(!module.assignable({Kind::NullableInt}, actual));
                    CHECK(!module.assignable(actual, {Kind::NullableInt}));
                    for (const auto other : {2u, 3u, 4u, 5u, 6u, 7u, 9u})
                        CHECK(module.assignable(actual, optional(other)) == (tag == other));
                }
                altered.at(blob.offset + blob.size - 1) = 0x18; // NativeInt must not alias a fixed-width nullable.
            } else if (expected == Kind::CharSpan || expected == Kind::ReadOnlyCharSpan) {
                const auto changed = md::parse_image(altered.data(), altered.size());
                const auto actual = Module(changed).type(spec);
                const auto kind = expected == Kind::CharSpan ? Kind::Span : Kind::ReadOnlySpan;
                CHECK((actual == Type{kind, 9}));
                for (const auto other : {Type{expected}, Type{kind}}) {
                    CHECK(!module.assignable(actual, other) && !module.assignable(other, actual));
                }
                altered.at(blob.offset + blob.size - 1) = 0x19; // Unsupported native unsigned element.
            }
            const auto invalid = md::parse_image(altered.data(), altered.size());
            rejects(5, [&] { Module(invalid).type(spec); }, name);
            CHECK(module.type(spec) == Type{expected});
            ++operands;
        } else {
            const auto signature = module.signature(token);
            auto same = [&](Kind result, std::initializer_list<Kind> args) {
                CHECK(!signature.instance && signature.result == Type{result});
                CHECK(signature.parameters.size() == args.size());
                size_t i = 0;
                for (auto arg : args) CHECK(signature.parameters.at(i++) == Type{arg});
            };
            if (name == "Chars") same(Kind::ReadOnlyCharSpan, {Kind::CharArray, Kind::CharSpan});
            else if (name == "Address") same(Kind::CharAddress, {Kind::CharAddress});
            else if (name == "Objects") same(Kind::ObjectArray, {Kind::ObjectArray});
            else if (name == "Strings") same(Kind::StringArray, {Kind::StringArray});
            else if (name == "Buffer") same(Kind::ReadOnlyMemory, {Kind::Memory});
            else if (name == "Nullable") same(Kind::NullableInt, {Kind::NullableInt});
            else if (name == "UnsignedNullable") {
                CHECK(!signature.instance && signature.result == Type{Kind::Void});
                CHECK((signature.parameters == std::vector<Type>{{Kind::NullableNumeric, 9}}));
            }
            else if (name == "NarrowNullable") {
                CHECK(!signature.instance && signature.result == Type{Kind::Void});
                CHECK((signature.parameters == std::vector<Type>{{Kind::NullableNumeric, 6},
                                                                  {Kind::NullableNumeric, 7}}));
            }
            else if (name == "CharNullable") {
                CHECK((!signature.instance && signature.result == Type{Kind::NullableNumeric, 3}));
                CHECK(signature.parameters == std::vector<Type>{signature.result});
            }
            else if (name == "ByteNullable") {
                CHECK(!signature.instance && signature.result == Type{Kind::Void});
                CHECK((signature.parameters == std::vector<Type>{{Kind::NullableNumeric, 4},
                                                                  {Kind::NullableNumeric, 5}}));
            }
            else if (name == "Positive") same(Kind::I32, {Kind::I32});
            else {
                CHECK(name == "Read");
                same(Kind::I32, {Kind::NullableInt});
            }
            ++methods;
        }
    }
    CHECK(rejected == 12 && locals == 35 && methods == 13 && operands == 5);
    std::cout << "35 buffer, event, numeric and scoped locals, 13 signatures, 5 type operands and 17 rejections OK\n";
}

void check_projection_slots(const Module& module) {
    const auto owner = find(module, "ProjectionSlots");
    const std::vector<Type> collections{{Kind::LongArray}, {Kind::SystemArray}, {Kind::ArrayEnumerator},
        {Kind::ReadOnlyArray}, {Kind::ITuple}};
    const std::vector<Type> chars{{Kind::CharEnumerator}, {Kind::StringRuneEnumerator}, {Kind::SpanRuneEnumerator},
        {Kind::SpanLineEnumerator}, {Kind::WriteHandler}, {Kind::CharMemory}, {Kind::ReadOnlyCharMemory}};
    const std::vector<Type> metadata{{Kind::ExceptionData}, {Kind::ExceptionMethod},
        {Kind::MethodInfo}, {Kind::CancelToken}};
    for (const auto type : collections) {
        CHECK(module.assignable(type, {Kind::Null}));
        CHECK(!module.assignable({Kind::Object}, type));
        for (auto other : collections) CHECK(module.assignable(type, other) == (type == other));
    }
    for (auto type : chars) CHECK(module.assignable(type, {Kind::Null}) == (type.kind == Kind::CharEnumerator));
    CHECK(module.assignable({Kind::ITuple}, {Kind::Tuple, 1}));
    CHECK(module.assignable({Kind::ITuple}, {Kind::Tuple, 21}));
    CHECK(!module.assignable({Kind::ITuple}, {Kind::Tuple, 22}));
    CHECK(!module.assignable({Kind::ITuple}, {Kind::ValueTuple, 2}));
    unsigned locals = 0, positive = 0, fields = 0, rejected = 0;
    for (const auto& entry : module.owners) {
        if (entry.second != owner) continue;
        const auto token = entry.first;
        if (token >> 24 == 4) {
            const auto name = module.tables.string(module.tables.get(4, token & 0xffffffu, 1));
            if (name == "AssemblyLoaded" || name == "Resolve" || name == "Unhandled") {
                const auto slot = module.field(token);
                CHECK(slot.is_static && slot.type.kind == Kind::Delegate && slot.type.token >> 24 == 1);
                ++fields;
            } else {
                rejects(5, [&] { module.field(token); });
                ++rejected;
            }
            continue;
        }
        const auto& method = module.image.methods.at((token & 0xffffffu) - 1);
        const auto& name = method.name;
        if (name == "BadPointer") {
            CHECK(module.locals(method) == std::vector<Type>{{Kind::StackPtr}});
            ++locals;
        } else if (name == "BadArray") {
            CHECK(module.locals(method) == std::vector<Type>{{Kind::ULongArray}});
            ++locals;
            const auto blob = module.tables.blob(module.tables.get(17, method.local_signature & 0xffffffu, 0));
            auto bytes = module.image.bytes;
            CHECK(blob.size == 4 && bytes.at(blob.offset + 2) == 0x1d && bytes.at(blob.offset + 3) == 0x0b);
            const auto index = (token & 0xffffffu) - 1;
            bytes.at(blob.offset + 3) = 0x0a; // long[] shares the width but has a distinct slot.
            const auto other = md::parse_image(bytes.data(), bytes.size());
            CHECK(Module(other).locals(other.methods.at(index)) == std::vector<Type>{{Kind::LongArray}});
            bytes.at(blob.offset + 3) = 0x0d;
            const auto changed = md::parse_image(bytes.data(), bytes.size());
            CHECK(Module(changed).locals(changed.methods.at(index)) == std::vector<Type>{{Kind::DoubleArray}});
            for (const auto other_kind : {Kind::LongArray, Kind::ULongArray}) {
                CHECK(!module.assignable({Kind::DoubleArray}, {other_kind}));
                CHECK(!module.assignable({other_kind}, {Kind::DoubleArray}));
            }
            bytes.at(blob.offset + 3) = 0x18; // NativeInt[] has no local slot.
            const auto invalid = md::parse_image(bytes.data(), bytes.size());
            rejects(5, [&] { Module(invalid).locals(invalid.methods.at(index)); }, name);
            CHECK(module.locals(method) == std::vector<Type>{{Kind::ULongArray}});
            ++rejected;
        } else if (name.find("Bad") == 0) {
            rejects(5, [&] { module.locals(method); });
            ++rejected;
        } else if (name == "WrongPair" || name == "WrongReturn") {
            // Both historical rejection fixtures now have local by-value
            // slots. Change just the field order, then the signedness.
            const bool parameter = name == "WrongPair";
            const auto projected = [&](const Module& source) {
                const auto sig = source.signature(token);
                CHECK(!sig.instance && sig.parameters.size() == 1);
                CHECK(parameter ? sig.result == Type{} : sig.parameters.front() == Type{Kind::I32});
                return parameter ? sig.parameters.front() : sig.result;
            };
            const auto original = projected(module);
            auto bytes = module.image.bytes;
            const auto last = method.signature_offset + method.signature_size - (parameter ? 1 : 2);
            CHECK(bytes.at(last - 2) == 2 && bytes.at(last - 1) == 8 && bytes.at(last) == (parameter ? 8 : 10));
            const auto changed = [&] {
                const auto image = md::parse_image(bytes.data(), bytes.size());
                return projected(Module(image));
            };
            if (parameter) CHECK((original == Type{Kind::ValueTuple, 2}));
            bytes.at(last) = 10;
            const auto forward = changed();
            check_mixed_fields(forward, Kind::I32, Kind::I64);
            if (!parameter) CHECK(original == forward);
            std::swap(bytes.at(last - 1), bytes.at(last));
            const auto reverse = changed();
            check_mixed_fields(reverse, Kind::I64, Kind::I32);
            CHECK(!module.assignable(forward, reverse) && !module.assignable(reverse, forward));
            bytes.at(last - 1) = 11; // UInt64 cannot reuse the Int64 projection.
            rejects(5, changed, name);
            CHECK(projected(module) == original);
            ++positive;
            ++rejected;
        } else if (name == "WrongDelegateArgument") {
            // A direct MethodDef parameter uses the exact Assembly TypeRef.
            // This alone gives no permission to install an event callback.
            const auto sig = module.signature(token);
            CHECK(!sig.instance && sig.result == Type{} && sig.parameters.size() == 1);
            const auto argument = sig.parameters.front();
            CHECK(argument.kind == Kind::AssemblyContext && (argument.token >> 24) == 1);
            CHECK(runtime_type(module, argument.token & 0xffffffu, "Assembly", "System.Reflection"));
            ++positive;
        } else if (name.find("Wrong") == 0) {
            rejects(5, [&] { module.signature(token); }, name);
            ++rejected;
        } else if (name == "Collections" || name == "Characters" || name == "Stack" || name == "Metadata") {
            const auto slots = module.locals(method);
            if (name == "Collections") CHECK(slots == collections);
            if (name == "Characters") CHECK(slots == chars);
            if (name == "Stack") CHECK(slots == std::vector<Type>{{Kind::StackPtr}});
            if (name == "Metadata") CHECK(slots == metadata);
            locals += static_cast<unsigned>(slots.size());
        } else {
            const auto sig = module.signature(token);
            const auto& args = sig.parameters;
            if (name == "Pair" || name == "Octet") {
                CHECK((sig.result == Type{Kind::ValueTuple, name == "Pair" ? 2u : 8u}));
                CHECK(args == std::vector<Type>{{Kind::I32}});
            } else if (name == "Identity") {
                CHECK(sig.result == Type{Kind::StringComparer} && args == std::vector<Type>{sig.result});
            } else if (name == "View") {
                CHECK(sig.result == Type{Kind::ReadOnlyCharMemory} && args == std::vector<Type>{{Kind::CharMemory}});
            } else if (name == "Unloading") {
                CHECK(args.size() == 1 && args.at(0).kind == Kind::AssemblyContext);
            } else {
                CHECK(name == "Loaded" || name == "Resolution" || name == "Fault");
                CHECK(args.size() == 2 && args.at(0) == Type{Kind::Object});
                CHECK(args[1].kind == (name == "Fault" ? Kind::UnhandledEvent : Kind::AssemblyContext));
                CHECK(sig.result.kind == (name == "Resolution" ? Kind::AssemblyContext : Kind::Void));
            }
            ++positive;
        }
    }
    CHECK(locals == 19 && positive == 11 && fields == 3 && rejected == 11);
    std::cout << "candidate signatures: 19 locals, 11 methods, 3 delegate fields, 11 rejections OK\n";
}

void check_format_slots(const Module& module) {
    const auto owner = find(module, "FormatSlots");
    const std::vector<Type> locals{{Kind::RuntimeType}, {Kind::CompositeFormat}, {Kind::InvariantCulture},
        {Kind::RangeArray}, {Kind::RangeSpan}, {Kind::ReadOnlyStringSpan}, {Kind::ReadOnlyObjectSpan},
        {Kind::SpanSplitEnumerator}};
    for (size_t i = 0; i < locals.size(); ++i) {
        CHECK(module.assignable(locals[i], {Kind::Null}) == (i < 4));
        for (size_t j = 0; j < locals.size(); ++j) CHECK(module.assignable(locals[i], locals[j]) == (i == j));
    }
    unsigned accepted = 0, rejected = 0;
    for (const auto& entry : module.owners) {
        if (entry.second != owner) continue;
        const auto token = entry.first;
        if (token >> 24 == 4) {
            rejects(5, [&] { module.field(token); }, "FormatSlots.Field");
            ++rejected;
            continue;
        }
        const auto& method = module.image.methods.at((token & 0xffffffu) - 1);
        const auto& name = method.name;
        if (name == "Slots") {
            CHECK(module.locals(method) == locals);
        } else if (name == "DynamicSlots") {
            const auto values = module.locals(method);
            CHECK(values.size() == 3 && values[0].kind == Kind::Object && (values[0].token >> 24) == 1);
            CHECK(values[1] == module.type(find(module, "FormatDynamic")));
            CHECK(values[2] == module.type(find(module, "FormatDerived")));
            CHECK(module.assignable(values[0], values[1]) && module.assignable(values[0], values[2]));
            CHECK(!module.assignable(values[2], values[0]) && !module.assignable(values[1], values[0]));
            const auto scope = module.tables.get(1, values[0].token & 0xffffffu, 0);
            CHECK((scope & 3u) == 2);
            const auto key = module.tables.blob(module.tables.get(35, scope >> 2, 5));
            CHECK(key.size == 8);
            auto bytes = module.image.bytes;
            bytes.at(key.offset) ^= 1;
            const auto changed = md::parse_image(bytes.data(), bytes.size());
            const Module invalid(changed);
            for (const auto entry_type : values) rejects(5, [&] { invalid.type(entry_type.token); }, "DynamicSlots owner");
            rejected += 3;
        } else if (name == "LocalType") {
            const auto call = module.signature(token);
            CHECK(!call.instance && call.result == Type{});
            CHECK((call.parameters == std::vector<Type>{{Kind::RuntimeType}}));
        } else if (name == "BadSpan") {
            const auto call = module.signature(token);
            CHECK(!call.instance && call.result == Type{});
            CHECK(call.parameters == std::vector<Type>{{Kind::StringSpan}});
            auto bytes = module.image.bytes;
            const auto last = method.signature_offset + method.signature_size - 1;
            CHECK(bytes.at(last) == 0x0e);
            bytes.at(last) = 0x19; // Span<nuint> cannot use the Span<string> projection.
            const auto changed = md::parse_image(bytes.data(), bytes.size());
            rejects(5, [&] { Module(changed).signature(token); }, name);
            ++rejected;
        } else if (name == "BadSplit") {
            rejects(5, [&] { module.locals(method); }, name);
            ++rejected;
            continue;
        } else if (name.find("Bad") == 0) {
            rejects(5, [&] { module.signature(token); }, name);
            ++rejected;
            continue;
        } else if (name == "ExceptionRaised") {
            const auto call = module.signature(token);
            CHECK((call.parameters == std::vector<Type>{{Kind::Object}, {Kind::ExceptionEvent}}));
        } else {
            const auto result = name == "Format" ? Kind::CompositeFormat :
                                name == "Strings" ? Kind::ReadOnlyStringSpan : Kind::ReadOnlyObjectSpan;
            const auto call = module.signature(token);
            CHECK(call.result == Type{result} && call.parameters == std::vector<Type>{call.result});
        }
        ++accepted;
    }
    CHECK(accepted == 8 && rejected == 10);
    std::cout << "11 format, span and dynamic locals, 6 signatures, 10 rejections OK\n";
}

void check_runtime_assignments(const Module& module, const std::vector<Type>& values) {
    // .NET 10.0.14 RuntimeSlots.Slots, indexed by LocalIndex. Each row is
    // target.IsAssignableFrom(source) for all source columns. See README.txt.
    constexpr std::string_view rows[] = {
        "100000000000000", // NormalizationForm
        "010000000000000", // StringBuilder.ChunkEnumerator
        "001000000000000", // CompareInfo
        "000100000000000", // FormattableString
        "000010000000000", // SerializationInfo
        "000001000000000", // StreamingContext
        "000000100000000", // FormatterConverter
        "000000010000000", // HandledEventArgs
        "000000001000000", // Assembly[]
        "000000000100000", // AssemblyLoadContext[]
        "000000001010000", // IEnumerable<Assembly>
        "000000000101000", // IEnumerable<AssemblyLoadContext>
        "000000000000100", // ArraySegment<int>.Enumerator
        "000000000000010", // ArgIterator
        "000000000000001", // RuntimeArgumentHandle
    };
    constexpr std::string_view accepts_null = "001110111111000";
    CHECK(values.size() == std::size(rows) && values.size() == accepts_null.size());
    for (size_t target = 0; target < values.size(); ++target) {
        CHECK(rows[target].size() == values.size());
        CHECK(module.assignable(values[target], {Kind::Null}) == (accepts_null[target] == '1'));
        for (size_t source = 0; source < values.size(); ++source) {
            const bool expected = rows[target][source] == '1';
            if (module.assignable(values[target], values[source]) != expected) {
                throw std::runtime_error("RuntimeSlots.Slots source " + std::to_string(source) +
                                         " -> target " + std::to_string(target) +
                                         (expected ? " unexpectedly rejected" : " unexpectedly accepted"));
            }
        }
    }
}

void check_runtime_array(const Module& module, uint32_t array, uint32_t handle, Type assemblies) {
    CHECK(array && handle && assemblies.kind == Kind::AssemblyArray);
    const auto signature = module.signature(array);
    CHECK(!signature.instance && signature.result == Type{Kind::Void});
    CHECK(signature.parameters == std::vector<Type>{assemblies});

    // Both MethodDefs are static void with one parameter. Keep SZARRAY
    // and substitute Handle's real CLASS HandledEventArgs for CLASS Assembly.
    const auto& tables = module.tables;
    const auto target = tables.blob(tables.get(6, array & 0xffffffu, 4));
    const auto source = tables.blob(tables.get(6, handle & 0xffffffu, 4));
    CHECK(source.size > 4 && target.size == source.size + 1);
    auto bytes = module.image.bytes;
    CHECK(bytes.at(target.offset + 3) == 0x1d && bytes.at(target.offset + 4) == 0x12);
    CHECK(bytes.at(source.offset + 3) == 0x12);
    std::copy_n(module.image.bytes.data() + source.offset + 3, source.size - 3,
                bytes.data() + target.offset + 4);
    const auto changed = md::parse_image(bytes.data(), bytes.size());
    const Module altered(changed);
    rejects(5, [&] { altered.signature(array); });
}

void check_runtime_slots(const Module& module) {
    const auto owner = find(module, "RuntimeSlots");
    const auto binder = find(module, "MetaBase");
    CHECK((module.type(binder) == Type{Kind::Object, binder}));
    CHECK(!allowed_instance(module, binder));
    unsigned accepted = 0, rejected = 0;
    uint32_t array = 0, handle = 0;
    Type assemblies{};
    for (const auto& entry : module.owners) {
        if (entry.second != owner) continue;
        const auto token = entry.first;
        if (token >> 24 == 4) {
            rejects(5, [&] { module.field(token); });
            ++rejected;
            continue;
        }
        const auto& method = module.image.methods.at((token & 0xffffffu) - 1);
        const auto& name = method.name;
        if (name == "Slots") {
            const auto values = module.locals(method);
            CHECK(values.size() == 15);
            const auto events = values[7].token;
            const auto assembly = values[8].token;
            const auto context = values[9].token;
            CHECK(assembly != context && (assembly >> 24) == 1 && (context >> 24) == 1 && (events >> 24) == 1);
            CHECK((values == std::vector<Type>{{Kind::I32}, {Kind::ChunkEnumerator}, {Kind::CompareInfo},
                {Kind::Formattable}, {Kind::SerializationInfo}, {Kind::StreamingContext}, {Kind::FormatterConverter},
                {Kind::ComponentEvent, events}, {Kind::AssemblyArray, assembly}, {Kind::AssemblyArray, context},
                {Kind::AssemblyEnumerable, assembly}, {Kind::AssemblyEnumerable, context},
                {Kind::SegmentEnumerator}, {Kind::ArgIterator}, {Kind::ArgumentHandle}}));
            CHECK(module.type(events) == values[7]);
            CHECK(module.type(assembly).kind == Kind::AssemblyContext);
            CHECK(module.type(context).kind == Kind::AssemblyContext);
            CHECK(module.tables.string(module.tables.get(1, assembly & 0xffffffu, 1)) == "Assembly");
            CHECK(module.tables.string(module.tables.get(1, context & 0xffffffu, 1)) == "AssemblyLoadContext");
            check_runtime_assignments(module, values);
            assemblies = values[8];
        } else if (name == "BadArray") {
            array = token;
        } else if (name == "BadInterface") {
            const auto call = module.signature(token);
            CHECK(!call.instance && call.result == Type{Kind::Void});
            CHECK((call.parameters == std::vector<Type>{{Kind::FormatterConverter, 1}}));
        } else if (name == "BadItems") {
            rejects(5, [&] { module.locals(method); });
            ++rejected;
            continue;
        } else if (name.find("Bad") == 0) {
            rejects(5, [&] { module.signature(token); });
            ++rejected;
            continue;
        } else {
            const auto call = module.signature(token);
            if (name == "Format") {
                CHECK(call.result == Type{Kind::Formattable} && call.parameters == std::vector<Type>{call.result});
            } else if (name == "Bind") {
                CHECK((call.result == Type{Kind::DynamicHandle, 3}));
                CHECK((call.parameters == std::vector<Type>{call.result, {Kind::DynamicHandle, 8}}));
            } else if (name == "Handle") {
                CHECK(call.parameters.size() == 1 && call.parameters[0].kind == Kind::ComponentEvent);
                CHECK(call.parameters[0] == module.type(call.parameters[0].token));
                handle = token;
            } else {
                CHECK(name == "Save");
                CHECK((call.parameters == std::vector<Type>{{Kind::SerializationInfo}, {Kind::StreamingContext},
                                                            {Kind::FormatterConverter}}));
            }
        }
        ++accepted;
    }
    CHECK(accepted == 7 && rejected == 7);
    check_runtime_array(module, array, handle, assemblies);
    std::cout << "15 runtime locals, 225 assignments, 15 null checks, 6 signatures, "
                 "7 rejections and 1 rejected array mutation OK\n";
}

void check_vararg_sites(const Module& module) {
    const auto& tables = module.tables;
    unsigned sites = 0, rejected = 0;
    uint32_t fixed = 0;
    for (uint32_t row = 1; row <= tables.count(10); ++row) {
        const auto parent = tables.get(10, row, 0);
        if ((parent & 7) != 3) continue;
        const auto& method = module.image.methods.at((parent >> 3) - 1);
        if (method.type != "VariableSlots") continue;
        const auto token = 0x0a000000u | row;
        const auto range = tables.blob(tables.get(10, row, 2));
        if (module.image.bytes.at(range.offset + range.size - 2) == 2) {
            rejects(5, [&] { module.signature(token); }); // optional Boolean
            ++rejected;
            continue;
        }
        const auto signature = module.signature(token);
        const auto count = method.name == "Empty" ? 1u : 2u;
        CHECK(!signature.instance && signature.result == Type{Kind::I32});
        CHECK(signature.parameters == std::vector<Type>(count, Type{Kind::I32}));
        if (method.name == "ReadFixed") fixed = token;
        ++sites;
    }
    CHECK(fixed && sites == 3 && rejected == 1);
    const auto range = tables.blob(tables.get(10, fixed & 0xffffffu, 2));
    const auto variant = [&](std::vector<uint8_t> payload, int32_t status) {
        CHECK(payload.size() == range.size);
        auto bytes = module.image.bytes;
        std::copy(payload.begin(), payload.end(), bytes.data() + range.offset);
        const auto image = md::parse_image(bytes.data(), bytes.size());
        const Module changed(image);
        rejects(status, [&] { changed.signature(fixed); });
    };
    variant({5, 2, 8, 8, 8, 8}, 3);       // missing sentinel
    variant({5, 2, 8, 0x41, 8, 8}, 3);    // before the fixed parameter
    variant({5, 2, 8, 8, 0x41, 0x41}, 3); // repeated sentinel
    variant({5, 1, 8, 8, 0x41, 8}, 3);    // trailing bytes
    variant({5, 2, 8, 9, 0x41, 8}, 5);    // UInt32 fixed argument
    variant({5, 2, 8, 8, 0x41, 9}, 5);    // UInt32 optional argument
    variant({5, 2, 2, 8, 0x41, 8}, 5);    // Boolean result
    variant({5, 0x90, 1, 8, 8, 8}, 7);   // 4097 slots
}

void check_variable_slots(const Module& module) {
    const auto owner = find(module, "VariableSlots");
    CHECK(allowed_instance(module, find(module, "LoaderChild")));
    unsigned accepted = 0, rejected = 0;
    for (const auto& entry : module.owners) {
        if (entry.second != owner) continue;
        const auto token = entry.first;
        if (token >> 24 == 4) {
            rejects(5, [&] { module.field(token); });
            ++rejected;
            continue;
        }
        const auto& method = module.image.methods.at((token & 0xffffffu) - 1);
        const auto& name = method.name;
        if (name == "Slots") {
            const auto locals = module.locals(method);
            CHECK((locals == std::vector<Type>{{Kind::StrongBox}, {Kind::StrongBox}, {Kind::SpanEnumerator},
                {Kind::ReadOnlySpanEnumerator}, {Kind::MemoryHandle}, {Kind::GCHandle}, {Kind::SearchChars},
                {Kind::SearchStrings}, {Kind::BooleanArray}, {Kind::BooleanList}}));
            for (size_t i = 0; i < locals.size(); ++i) {
                CHECK(module.assignable(locals[i], {Kind::Null}) == (i < 2 || i >= 6));
                CHECK(!module.assignable({Kind::Object}, locals[i]));
            }
            CHECK(!module.assignable(locals[6], locals[7]));
            CHECK(!module.assignable(locals[8], locals[9]));
        } else if (name == "BadSearch") {
            rejects(5, [&] { module.locals(method); });
            ++rejected;
            continue;
        } else if (name == "BadOptional" || name == "All" || name == ".ctor") {
            continue;
        } else if (name.find("Bad") == 0) {
            rejects(5, [&] { module.signature(token); });
            ++rejected;
            continue;
        } else if (name == "Accept" || name == "AcceptInterface") {
            const auto call = module.signature(token);
            CHECK(call.result == Type{Kind::StrongBox} && call.parameters == std::vector<Type>{call.result});
        } else {
            const auto call = module.signature(token);
            CHECK(method.calling_convention == 5 && !call.instance && call.result == Type{Kind::I32});
            CHECK(call.parameters == std::vector<Type>(name == "Read" ? 0u : 1u, Type{Kind::I32}));
        }
        ++accepted;
    }
    CHECK(accepted == 6 && rejected == 6);
    check_vararg_sites(module);
    std::cout << "10 framework locals, 5 signatures, 3 vararg MemberRefs, 15 rejections OK\n";
}

// The original BadProvider fixture now has a valid MethodDef parameter.
// Keep the interface distinct from the concrete slot of ICustomFormatter.Format.
void check_provider_slot(const Module& module, uint32_t token) {
    const auto& tables = module.tables;
    const auto range = tables.blob(tables.get(6, token & 0xffffffu, 4));
    Shape shape(module, range);
    uint32_t provider = 0;
    CHECK(shape.take({0, 1, 1, 0x12}) && shape.runtime("IFormatProvider", "System", &provider) && shape.end());
    const auto sig = module.signature(token);
    CHECK(!sig.instance && sig.result == Type{} && sig.parameters == std::vector<Type>{number_provider});
    CHECK(number_provider != Type{Kind::InvariantCulture} && number_provider != invariant_number_info);
    const auto row = provider & 0xffffffu;
    const auto identity = tables.offset(1, row, 0);
    CHECK(rejects(5, [&] { module.type(provider); }) == identity);

    auto bytes = module.image.bytes;
    const auto reject = [&](size_t offset) {
        const auto image = md::parse_image(bytes.data(), bytes.size());
        const Module changed(image);
        CHECK(rejects(5, [&] { changed.signature(token); }) == offset);
        bytes = module.image.bytes;
    };
    bytes.at(range.offset + 3) = 0x11; // VALUETYPE with the original interface token.
    reject(identity);
    const auto scope = tables.get(1, row, 0);
    CHECK((scope & 3u) == 2);
    const auto key = tables.blob(tables.get(35, scope >> 2, 5));
    CHECK(key.size == 8);
    bytes.at(key.offset) ^= 1;
    reject(identity);
    // Reuse the same encoded TypeRef as a return type. Signature projection
    // alone does not permit byref or array returns of the interface.
    bytes.at(range.offset + 1) = 0;
    bytes.at(range.offset + 2) = 0x10;
    reject(identity);
    bytes.at(range.offset + 1) = 0;
    bytes.at(range.offset + 2) = 0x1d;
    reject(range.offset + 2);
    auto first = bytes.begin() + range.offset;
    std::rotate(first + 2, first + 3, first + range.size);
    bytes.at(range.offset + range.size - 1) = 8; // IFormatProvider (Int32)
    const auto image = md::parse_image(bytes.data(), bytes.size());
    const auto returned = Module(image).signature(token);
    CHECK(!returned.instance && returned.result == number_provider);
    CHECK(returned.parameters == std::vector<Type>{{Kind::I32}});
    CHECK(module.signature(token).parameters == sig.parameters);
}

void check_framework_slots(const Module& module) {
    const auto owner = find(module, "FrameworkSlots");
    const auto manager = find(module, "SlotsManager");
    const auto custom = find(module, "SlotsCustom");
    const auto binder = find(module, "SlotsSiteBinder");
    CHECK(allowed_instance(module, binder));
    const auto concrete = module.type(manager);
    CHECK(allowed_instance(module, manager));
    CHECK(module.type(find(module, "SlotsComparer")).kind == Kind::Object);
    CHECK(module.type(find(module, "SlotsFormattable")).kind == Kind::Object);
    unsigned accepted = 0, rejected = 0;
    for (const auto& entry : module.owners) {
        if (entry.second != owner && entry.second != manager && entry.second != custom && entry.second != binder) continue;
        const auto token = entry.first;
        if (token >> 24 == 4) {
            const auto field = module.tables.string(module.tables.get(4, token & 0xffffffu, 1));
            if (field == "BadDecimal" || field == "BadTime") {
                rejects(5, [&] { module.field(token); });
                ++rejected;
                continue;
            }
            CHECK(module.field(token).type == (field == "Observer" ? observer_int : dynamic_detail::int_site));
            ++accepted;
            continue;
        }
        const auto& method = module.image.methods.at((token & 0xffffffu) - 1);
        const auto& name = method.name;
        if (name == ".ctor" || name == "Unpin" || name == "GetSpan") continue;
        if (name == "BadDispose") {
            check_parameter_boundary(module, method, true);
            ++accepted;
            ++rejected;
            continue;
        }
        if (name == "BadProvider") {
            CHECK(entry.second == owner);
            check_provider_slot(module, token);
            ++accepted;
            continue;
        }
        if (name.find("Bad") == 0) {
            rejects(5, [&] { module.signature(token); }, name);
            ++rejected;
            continue;
        }
        const auto call = module.signature(token);
        if (name == "Slots") {
            const auto locals = module.locals(method);
            CHECK((locals == std::vector<Type>{concrete, manager_type, memory_owner_type, pinnable_type,
                {Kind::TimeSpan}, {Kind::NullableBool}, {Kind::Decimal}, dynamic_detail::int_site,
                {Kind::DynamicHandle, dynamic_detail::int_site.token + 6}, {Kind::I32}, {Kind::I32}}));
            for (const auto type : {manager_type, memory_owner_type, pinnable_type}) {
                CHECK(module.assignable(type, concrete) && module.assignable(type, manager_type));
                CHECK(!module.assignable(concrete, type) && !module.assignable(type, module.type(custom)));
            }
            CHECK(!module.assignable(manager_type, memory_owner_type));
            CHECK(!module.assignable(pinnable_type, memory_owner_type));
        } else if (name == "BooleanNullable") {
            CHECK(!call.instance && call.result == Type{Kind::NullableBool});
            CHECK(call.parameters == std::vector<Type>{call.result});
        } else if (name == "Copy") {
            CHECK(call.result == Type{Kind::Decimal} && call.parameters == std::vector<Type>{call.result});
        } else if (name == "Bind") {
            CHECK(call.instance && call.result == dynamic_detail::expression);
            CHECK((call.parameters == std::vector<Type>{{Kind::ObjectArray}, dynamic_detail::parameter_view,
                                                        dynamic_detail::label_target}));
        } else if (name == "Subscribe") {
            CHECK(call.result == subscription);
            CHECK((call.parameters == std::vector<Type>{observable_int, observer_int}));
        } else if (name == "Resolve") {
            CHECK(call.result.kind == Kind::AssemblyContext && call.parameters.size() == 2);
            CHECK(call.parameters[0].kind == Kind::AssemblyContext && call.parameters[1].kind == Kind::AssemblyContext);
            CHECK(call.result != call.parameters[0] && call.parameters[1] != call.parameters[0]);
        } else if (name == "ResolveNative") {
            CHECK(call.result.kind == (sizeof(void*) == 4 ? Kind::I32 : Kind::I64));
            CHECK(call.parameters.at(0).kind == Kind::AssemblyContext);
        } else if (name == "Failure") {
            CHECK(call.parameters.at(1) == Type{Kind::SafeSerializationEvent});
        } else if (name == "Dispose") {
            CHECK((call.parameters == std::vector<Type>{{Kind::I32, 2}}));
        } else if (name == "Pin") {
            CHECK(call.result == Type{Kind::MemoryHandle});
        } else {
            CHECK(name == "Format" && entry.second == custom && call.instance && call.result == Type{Kind::String});
            CHECK((call.parameters == std::vector<Type>{{Kind::String}, {Kind::Object}, {Kind::InvariantCulture}}));
        }
        ++accepted;
    }
    CHECK(accepted == 15 && rejected == 8);
    unsigned owners = 0;
    for (uint32_t row = 1; row <= module.tables.count(1); ++row) {
        const auto name = module.tables.string(module.tables.get(1, row, 1));
        if (name != "AssemblyHashAlgorithm" && name != "CSharpBinderFlags" && name != "StringSplitOptions") continue;
        const auto token = 0x01000000u | row;
        CHECK((module.type(token) == Type{Kind::LiteralOwner, token}));
        ++owners;
    }
    CHECK(owners == 3);
    std::cout << "11 framework locals, 13 signatures, 2 fields, 3 literal owners, "
                 "8 rejected declarations and 5 provider rejections OK\n";
}

// Static fields may retain the exact closed Task or completion source.
// Boolean and Int32 have distinct identities even though both use an I32 stack slot.
void check_static_task_field(const Module& module, uint32_t token, uint32_t owner, bool source) {
    const auto& tables = module.tables;
    const auto range = tables.blob(tables.get(4, token & 0xffffffu, 2));
    Shape shape(module, range);
    CHECK(shape.take({6, 0x15, 0x12}) &&
          shape.runtime(source ? "TaskCompletionSource`1" : "Task`1", "System.Threading.Tasks") &&
          shape.end({1, 8}));
    const auto integer = source ? Type{Kind::TaskSource} : Type{Kind::TaskValue, 1};
    const auto boolean = source ? Type{Kind::TaskSource, 2} : Type{Kind::TaskValue, 5};
    const auto check = [&](const Module& image, Type expected) {
        const auto field = image.field(token);
        CHECK(field.owner == owner && field.is_static && !field.read_only && field.type == expected);
    };
    check(module, integer);
    auto bytes = module.image.bytes;
    const auto last = range.offset + range.size - 1;
    bytes.at(last) = 2;
    const auto other = md::parse_image(bytes.data(), bytes.size());
    check(Module(other), boolean);
    const auto reject = [&] {
        const auto image = md::parse_image(bytes.data(), bytes.size());
        const Module changed(image);
        CHECK(rejects(5, [&] { changed.field(token); }) == range.offset + 1);
    };
    bytes.at(last) = 9; // UInt32
    reject();
    bytes.at(last) = 8;
    bytes.at(range.offset + 2) = 0x11; // VALUETYPE instead of CLASS
    reject();
    check(module, integer);
}

void check_task_slots(const Module& module) {
    const auto owner = find(module, "TaskSlots");
    CHECK(allowed_instance(module, find(module, "SlotConstant")));
    unsigned locals = 0, methods = 0, fields = 0, rejected = 0;
    for (const auto& entry : module.owners) {
        if (entry.second != owner) continue;
        const auto token = entry.first;
        if (token >> 24 == 4) {
            const auto name = module.tables.string(module.tables.get(4, token & 0xffffffu, 1));
            if (name == "BadTaskField") {
                check_static_task_field(module, token, owner, false);
                ++fields;
                continue;
            }
            rejects(5, [&] { module.field(token); }, name);
            ++rejected;
            continue;
        }
        const auto& method = module.image.methods.at((token & 0xffffffu) - 1);
        const auto& name = method.name;
        if (name == ".ctor") continue;
        if (name.find("BadLocal") == 0) {
            rejects(5, [&] { module.locals(method); }, name);
            ++rejected;
            continue;
        }
        if (name == "BadInstanceRef") {
            check_parameter_boundary(module, method, true);
            ++methods;
            ++rejected;
            continue;
        }
        // Keep the original BadRef regression input. A direct static MethodDef
        // preserves the Boolean pointee, unlike an ordinary Int32 address.
        if (name == "BadRef") {
            const auto sig = module.signature(token);
            CHECK(!sig.instance && sig.result == Type{});
            CHECK((sig.parameters == std::vector<Type>{{Kind::ByRef, 0x02}}));
            ++methods;
            continue;
        }
        if (name.find("Bad") == 0) {
            rejects(5, [&] { module.signature(token); }, name);
            ++rejected;
            continue;
        }
        if (name == "Tasks") {
            const auto values = module.locals(method);
            CHECK((values == std::vector<Type>{{Kind::TaskValue}, {Kind::TaskValue, 1}, {Kind::TaskValue, 2},
                {Kind::TaskAwaiter}, {Kind::TaskAwaiter, 1}, {Kind::TaskAwaiter, 2},
                {Kind::ValueTaskInt}, {Kind::TaskAwaiter, 3}, {Kind::I32},
                {Kind::TaskArray}, {Kind::TaskValue, 3}, {Kind::TaskAwaiter, 4}}));
            for (size_t i = 0; i < values.size(); ++i) {
                CHECK(module.assignable(values[i], {Kind::Null}) == (i < 3 || i == 9 || i == 10));
                for (size_t j = 0; j < values.size(); ++j) {
                    CHECK(module.assignable(values[i], values[j]) == (i == j));
                }
            }
            locals += static_cast<unsigned>(values.size());
            continue;
        }
        if (name == "Objects") {
            const auto values = module.locals(method);
            CHECK(values.size() == 13);
            CHECK((values == std::vector<Type>{{Kind::IntList}, {Kind::IntListEnumerator}, {Kind::StringList},
                {Kind::StringList}, {Kind::AppDomain, values[4].token}, {Kind::AppDomain, values[5].token},
                {Kind::Uri}, {Kind::CancelSource}, {Kind::Attribute, values[8].token},
                {Kind::Attribute, values[9].token}, dynamic_detail::lambda_expr, dynamic_detail::lambda_expr,
                dynamic_detail::parameter_view}));
            CHECK(!module.assignable(values[4], values[5]) && !module.assignable(values[5], values[4]));
            CHECK(module.assignable(values[8], values[9]) && !module.assignable(values[9], values[8]));
            for (size_t i = 0; i < values.size(); ++i) {
                CHECK(module.assignable(values[i], {Kind::Null}) == (i != 1));
            }
            locals += static_cast<unsigned>(values.size());
            continue;
        }
        const auto sig = module.signature(token);
        CHECK(sig.instance == (name == "Instance"));
        if (name == "Flag") {
            CHECK((sig.parameters == std::vector<Type>{{Kind::I32, 2}, {Kind::I32}, {Kind::I32, 2}}));
            CHECK(sig.result == Type{Kind::I32});
        } else if (name == "Instance") {
            CHECK((sig.parameters == std::vector<Type>{{Kind::I32, 2}}));
            CHECK(sig.result == Type{Kind::I32});
        } else {
            const auto kind = name == "UriValue" ? Kind::Uri : name == "Time" ? Kind::TimeSpan :
                              name == "Source" ? Kind::CancelSource : Kind::StringList;
            CHECK(sig.result == Type{kind} && sig.parameters == std::vector<Type>{sig.result});
        }
        ++methods;
    }
    CHECK(locals == 25 && methods == 8 && fields == 1 && rejected == 15);
    std::cout << "25 task and collection locals, 8 signatures, 1 static task field, "
                 "15 rejected declarations and 2 field rejections OK\n";
}

void check_narrow_stores(const Module& module, size_t offset) {
    // Replace conv.i1 and conv.u1 with nop in a private copy. The input then
    // reaches stloc as a full Int32. Only storage semantics can narrow it.
    auto bytes = module.image.bytes;
    CHECK(bytes.size() <= UINT32_MAX);
    if (bytes.at(offset) == 0) ++offset;
    CHECK(bytes.at(offset) == 2 && bytes.at(offset + 1) == 0x67 && bytes.at(offset + 2) == 0x0a);
    CHECK(bytes.at(offset + 3) == 2 && bytes.at(offset + 4) == 0xd2 && bytes.at(offset + 5) == 0x0b);
    bytes[offset + 1] = bytes[offset + 4] = 0;
    uint64_t context = 0, assembly = 0, method = 0;
    CHECK(!novaclr_create(NOVACLR_ABI_V1, &context));
    try {
        CHECK(!novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &assembly));
        CHECK(!novaclr_resolve(context, assembly, "ByteSlots", "Narrow", "i32(i32)", &method));
        const int32_t input[]{0, 127, 128, 255, 256, -1, -129, INT32_MIN, INT32_MAX};
        for (auto value : input) {
            int32_t result = 0;
            CHECK(!novaclr_invoke_i32(context, method, &value, 1, &result));
            const auto low = static_cast<int32_t>(static_cast<uint32_t>(value) & 255u);
            CHECK(result == (low < 128 ? low : low - 256) * 256 + low);
        }
    } catch (...) {
        novaclr_destroy(context);
        throw;
    }
    CHECK(!novaclr_destroy(context));
}

void check_framework21_slots(const Module& module) {
    const auto owner = find(module, "Framework21Slots");
    unsigned methods = 0, rejected = 0, locals = 0;
    for (const auto& entry : module.owners) {
        if (entry.second != owner) continue;
        const auto token = entry.first;
        const auto& method = module.image.methods.at((token & 0xffffffu) - 1);
        const auto& name = method.name;
        if (name.find("Bad") == 0) {
            rejects(5, [&] { module.locals(method); });
            ++rejected;
        } else if (name == "Tasks") {
            const auto types = module.locals(method);
            CHECK(types.size() == 7 && types[5].token >> 24 == 0x81);
            CHECK((types == std::vector<Type>{{Kind::TaskSource, 1}, {Kind::TaskValue, 4},
                {Kind::TaskAwaiter, 5}, {Kind::TaskArray, 1}, {Kind::TaskSpan, 1},
                {Kind::TaskInline, types[5].token}, {Kind::AsyncBuilder, 1}}));
            CHECK(!module.assignable(types[0], {Kind::TaskSource}));
            CHECK(!module.assignable(types[3], {Kind::TaskArray}));
            locals += static_cast<unsigned>(types.size());
        } else if (name == "Values") {
            const auto types = module.locals(method);
            CHECK((types == std::vector<Type>{{Kind::IntOrdered}, {Kind::IPAddress}, {Kind::I32},
                {Kind::Encoding}, {Kind::Encoding}, {Kind::Encoding}, {Kind::NativePair, 4},
                {Kind::NativePair, 11}, {Kind::NativePair, 13}}));
            CHECK(module.assignable({Kind::IntEnumerable}, types[0]));
            CHECK(!module.assignable(types[0], {Kind::IntEnumerable}));
            for (size_t i = 0; i < types.size(); ++i) {
                CHECK(module.assignable(types[i], {Kind::Null}) == (i < 6 && i != 2));
            }
            locals += static_cast<unsigned>(types.size());
        } else {
            const auto sig = module.signature(token);
            const auto kind = name == "Echo" ? Kind::TaskValue : name == "Identifier" ? Kind::GuidValue :
                name == "Date" ? Kind::DateOnly : name == "Time" ? Kind::TimeOnly : name == "Codec" ? Kind::Encoding :
                name == "Memory" ? Kind::ByteMemory : name == "View" ? Kind::ReadOnlyByteMemory : Kind::ByteSegment;
            CHECK(!sig.instance && sig.result == Type{kind} && sig.parameters == std::vector<Type>{sig.result});
            ++methods;
        }
    }
    CHECK(locals == 16 && methods == 8 && rejected == 4);
    std::cout << "16 framework and task locals, 8 method signatures and 4 rejections OK\n";
}

void check_byte_slots(const Module& module) {
    const auto owner = find(module, "ByteSlots");
    unsigned accepted = 0, rejected = 0;
    for (const auto& entry : module.owners) {
        if (entry.second != owner) continue;
        const auto token = entry.first;
        if (token >> 24 == 4) {
            rejects(5, [&] { module.field(token); });
            ++rejected;
            continue;
        }
        const auto& method = module.image.methods.at((token & 0xffffffu) - 1);
        if (method.name == "Narrow") {
            CHECK((module.locals(method) == std::vector<Type>{{Kind::I32, 4}, {Kind::I32, 5}, {Kind::I32}}));
            CHECK(method.il_size >= 7);
            check_narrow_stores(module, method.il_offset);
            ++accepted;
        } else {
            const bool sign = method.name == "BadSignedArgument";
            CHECK(sign || method.name == "BadUnsignedArgument");
            const auto sig = module.signature(token);
            CHECK(!sig.instance && sig.result == Type{});
            CHECK((sig.parameters == std::vector<Type>{{Kind::I32, sign ? 4u : 5u}}));
            ++accepted;
        }
    }
    CHECK(accepted == 3 && rejected == 2);
    std::cout << "2 byte locals, 9 unconverted stores, 2 tagged parameters and 2 field rejections OK\n";
}

void check_literal_reflection_slots(const Module& module) {
    const auto owner = find(module, "LiteralReflectionSlots");
    unsigned accepted = 0, rejected = 0;
    for (const auto& entry : module.owners) {
        if (entry.second != owner) continue;
        const auto token = entry.first;
        if (token >> 24 == 4) {
            rejects(5, [&] { module.field(token); });
            ++rejected;
            continue;
        }
        const auto& method = module.image.methods.at((token & 0xffffffu) - 1);
        if (method.name != "Handles") {
            rejects(5, [&] { module.signature(token); });
            ++rejected;
            continue;
        }
        const auto locals = module.locals(method);
        CHECK(locals.size() == 4 && locals[3].token >> 24 == 1);
        const auto feature = locals[3].token;
        CHECK((locals == std::vector<Type>{{Kind::RuntimeType}, {Kind::FieldInfo}, {Kind::I32},
                                          {Kind::Attribute, feature}}));
        // The attribute remains constructible as an attribute even though
        // reflection can also inspect its public string literals.
        CHECK(module.type(feature) == locals[3] && literal_type(module, feature));
        CHECK(!literal_enum_type(module, feature));
        LiteralField field;
        CHECK(lookup_literal_field(module, feature, "RefStructs", field));
        CHECK(field.kind == LiteralKind::String && field.text == u"RefStructs");
        CHECK(lookup_literal_field(module, feature, "RequiredMembers", field));
        CHECK(field.kind == LiteralKind::String && field.text == u"RequiredMembers");
        CHECK(!lookup_literal_field(module, feature, "refstructs", field));
        CHECK(!lookup_literal_field(module, feature, "FeatureName", field));
        const auto row = feature & 0xffffffu;
        const auto ns = module.tables.offset(1, row, 2);
        const auto width = ns - module.tables.offset(1, row, 1);
        auto bytes = module.image.bytes;
        for (size_t i = 0; i < width; ++i) bytes.at(ns + i) = 0;
        const auto changed = md::parse_image(bytes.data(), bytes.size());
        const Module invalid(changed);
        CHECK(!literal_type(invalid, feature));
        CHECK(!lookup_literal_field(invalid, feature, "RequiredMembers", field));
        rejects(5, [&] { invalid.type(feature); });
        rejects(5, [&] { invalid.locals(method); });
        ++accepted;
    }
    CHECK(accepted == 1 && rejected == 4);
    std::cout << "4 literal reflection locals, 2 strings, 2 lookup misses, 4 storage and 2 identity rejections OK\n";
}

void check_async_slots(const Module& module) {
    const auto owner = find(module, "AsyncSlots");
    unsigned locals = 0, methods = 0, fields = 0, rejected = 0, operands = 0, awaiters = 0;
    for (const auto& entry : module.owners) {
        if (entry.second != owner) continue;
        const auto token = entry.first;
        if (token >> 24 == 4) {
            const auto name = module.tables.string(module.tables.get(4, token & 0xffffffu, 1));
            if (name == "BadSourceField") {
                check_static_task_field(module, token, owner, true);
                ++fields;
                continue;
            }
            rejects(5, [&] { module.field(token); }, name);
            ++rejected;
            continue;
        }
        const auto& method = module.image.methods.at((token & 0xffffffu) - 1);
        const auto& name = method.name;
        if (name == "BadSource") {
            const auto sig = module.signature(token);
            CHECK(!sig.instance && sig.result == Type{Kind::Void});
            CHECK(sig.parameters == std::vector<Type>{{Kind::TaskSource}});
            ++methods;
        } else if (name.find("BadLocal") == 0) {
            rejects(5, [&] { module.locals(method); });
            ++rejected;
        } else if (name.find("Bad") == 0) {
            rejects(5, [&] { module.signature(token); });
            ++rejected;
        } else if (name == "Echo") {
            const auto sig = module.signature(token);
            CHECK((!sig.instance && sig.result == Type{Kind::TaskValue, 1}));
            CHECK(sig.parameters == std::vector<Type>{sig.result});
            ++methods;
        } else if (name == "WhenAllType" || name == "WhenAnyType") {
            const auto& bytes = module.image.bytes;
            CHECK(method.il_size >= 5 && bytes.at(method.il_offset) == 0xd0);
            uint32_t spec = 0;
            for (unsigned i = 0; i < 4; ++i) {
                spec |= uint32_t{bytes.at(method.il_offset + 1 + i)} << (i * 8);
            }
            CHECK((spec >> 24) == 27);
            CHECK((module.type(spec) == Type{Kind::TaskAwaiter, name == "WhenAllType" ? 4u : 2u}));
            const auto blob = module.tables.blob(module.tables.get(27, spec & 0xffffffu, 0));
            CHECK(blob.size && bytes.at(blob.offset + blob.size - 1) == 8);
            auto altered = bytes;
            altered.at(blob.offset + blob.size - 1) = 9; // Replace only the nested Int32 by UInt32.
            const auto invalid = md::parse_image(altered.data(), altered.size());
            rejects(5, [&] { Module(invalid).type(spec); });
            ++awaiters;
        } else {
            const auto values = module.locals(method);
            if (name == "Handles") {
                CHECK((values == std::vector<Type>{{Kind::TaskSource}, {Kind::AsyncBuilder},
                                                   {Kind::ConfiguredTask}, {Kind::ConfiguredAwaiter}}));
                CHECK(!module.assignable({Kind::TaskValue, 1}, values[0]));
            } else {
                CHECK(name == "Framework");
                CHECK((values == std::vector<Type>{{Kind::UriBuilder}, {Kind::I32}, {Kind::I32},
                                                   {Kind::I32}, {Kind::OSPlatform}}));
            }
            for (size_t i = 0; i < values.size(); ++i) {
                CHECK(module.assignable(values[i], {Kind::Null}) == (i == 0));
            }
            locals += static_cast<unsigned>(values.size());
        }
    }
    for (uint32_t row = 1; row <= module.tables.count(1); ++row) {
        const auto name = module.tables.string(module.tables.get(1, row, 1));
        if (name != "Int64" && name != "UInt64") continue;
        CHECK(module.type(0x01000000u | row) == Type{name == "Int64" ? Kind::I64 : Kind::U64});
        ++operands;
    }
    CHECK(locals == 9 && methods == 2 && fields == 1 && rejected == 10 && operands == 2 && awaiters == 2);
    std::cout << "9 async and framework locals, 2 task signatures, 1 static source field, "
                 "2 integer and 2 awaiter operands, 14 rejections OK\n";
}

void check_listener_slots(const Module& module) {
    const auto owner = find(module, "ListenerSlots");
    const auto concrete = find(module, "SlotsTrace");
    const auto base = module.classes.at(concrete).base;
    CHECK(allowed_instance(module, concrete) && base >> 24 == 1);
    for (const auto name : {"OpenTrace", "IndirectTrace"}) {
        const auto type = find(module, name);
        CHECK(!allowed_instance(module, type));
        rejects(5, [&] { module.type(type); });
    }
    const auto scope = module.tables.get(1, base & 0xffffffu, 0);
    CHECK((scope & 3u) == 2 && module.tables.get(35, scope >> 2, 0) == 10);
    auto bytes = module.image.bytes;
    bytes.at(module.tables.offset(35, scope >> 2, 0)) ^= 1;
    const auto changed = md::parse_image(bytes.data(), bytes.size());
    const Module invalid(changed);
    rejects(5, [&] { invalid.type(concrete); });
    unsigned locals = 0, methods = 0, rejected = 0;
    for (const auto& entry : module.owners) {
        if (entry.second != owner) continue;
        const auto token = entry.first;
        if (token >> 24 == 4) {
            rejects(5, [&] { module.field(token); });
            ++rejected;
            continue;
        }
        const auto& method = module.image.methods.at((token & 0xffffffu) - 1);
        const auto& name = method.name;
        if (name.find("BadLocal") == 0) {
            rejects(5, [&] { module.locals(method); });
            ++rejected;
            continue;
        }
        if (name.find("Bad") == 0) {
            rejects(5, [&] { module.signature(token); });
            ++rejected;
            continue;
        }
        if (name == "Resume" || name == "Time") {
            const auto sig = module.signature(token);
            CHECK(!sig.instance);
            if (name == "Resume") {
                CHECK((sig.parameters == std::vector<Type>{{Kind::TaskValue, 1}} && sig.result == Type{Kind::I32}));
            } else {
                CHECK(sig.result == Type{Kind::DateTime} && sig.parameters == std::vector<Type>{sig.result});
            }
            ++methods;
            continue;
        }
        const auto values = module.locals(method);
        if (name == "Trace") {
            CHECK((values == std::vector<Type>{module.type(concrete), {Kind::TraceListeners}}));
            CHECK(module.assignable(values[1], {Kind::Null}) && !module.assignable({Kind::Object}, values[1]));
            rejects(5, [&] { invalid.locals(method); });
        } else if (name == "Expressions") {
            using namespace dynamic_detail;
            CHECK((values == std::vector<Type>{expression_view, expression_array, block_expr, runtime_variables,
                                               label_expr, loop_expr, invocation_expr}));
        } else if (name == "Values") {
            CHECK(values.size() == 5 && values[4].token >> 24 == 27);
            CHECK((values == std::vector<Type>{{Kind::DateTime}, {Kind::I32}, {Kind::I32}, {Kind::I32},
                                               {Kind::Delegate, values[4].token}}));
            CHECK(module.type(values[4].token) == values[4]);
        } else if (name == "Inline") {
            CHECK(values.size() == 1 && values[0].kind == Kind::TaskInline && values[0].token >> 24 == 1);
            CHECK(module.tables.string(module.tables.get(1, values[0].token & 0xffffffu, 1)) == "InlineArray3`1");
            CHECK(!module.assignable(values[0], {Kind::Null}));
        } else {
            CHECK(name == "Buffers");
            CHECK((values == std::vector<Type>{{Kind::IntEnumerable}, {Kind::TaskSpan}}));
            for (auto kind : {Kind::IntList, Kind::Array, Kind::ReadOnlyArray, Kind::Null}) {
                CHECK(module.assignable(values[0], {kind}));
            }
            CHECK(!module.assignable(values[0], {Kind::Array, concrete}));
            CHECK(!module.assignable(values[0], {Kind::StringList}));
            CHECK(!module.assignable(values[1], {Kind::Null}));
        }
        locals += static_cast<unsigned>(values.size());
    }
    CHECK(locals == 17 && methods == 2 && rejected == 9);
    std::cout << "17 listener, expression, continuation and date locals, 2 signatures, 13 rejections OK\n";
}

void check_calli(const Module& module) {
    rejects(3, [&] { module.standalone(0x06000001); });
    rejects(3, [&] { module.standalone(0x11000000); });
    rejects(3, [&] { module.standalone(0x11000001 + module.tables.count(17)); });
    uint32_t four = 0, accepted = 0, unsupported = 0, locals = 0;
    for (uint32_t row = 1; row <= module.tables.count(17); ++row) {
        const auto token = 0x11000000u | row;
        const auto range = module.tables.blob(module.tables.get(17, row, 0));
        const auto* data = module.image.bytes.data() + range.offset;
        const std::vector<uint8_t> bytes(data, data + range.size);
        if (bytes.at(0) == 7) {
            rejects(3, [&] { module.standalone(token); });
            ++locals;
        } else if (bytes == std::vector<uint8_t>{0, 4, 8, 8, 8, 8, 8}) {
            const auto signature = module.standalone(token);
            CHECK(!signature.instance && signature.result.kind == Kind::I32);
            CHECK(signature.parameters == std::vector<Type>(4, Type{Kind::I32}));
            four = token;
            ++accepted;
        } else if (bytes == std::vector<uint8_t>{0, 1, 8, 8}) {
            const auto signature = module.standalone(token);
            CHECK(!signature.instance && signature.result.kind == Kind::I32);
            CHECK(signature.parameters == std::vector<Type>{Type{Kind::I32}});
            ++accepted;
        } else if (bytes == std::vector<uint8_t>{0, 0, 1} ||
                   bytes == std::vector<uint8_t>{0, 1, 1, 8}) {
            const auto signature = module.standalone(token);
            CHECK(!signature.instance && signature.result.kind == Kind::Void);
            CHECK(signature.parameters == std::vector<Type>(bytes[1], Type{Kind::I32}));
            ++accepted;
        } else if (bytes == std::vector<uint8_t>{0, 1, 10, 10}) {
            const auto signature = module.standalone(token);
            CHECK(!signature.instance && signature.result.kind == Kind::I64);
            CHECK(signature.parameters == std::vector<Type>{Type{Kind::I64}});
            ++accepted;
        } else if (bytes == std::vector<uint8_t>{0, 1, 8, 0x10, 8}) {
            const auto signature = module.standalone(token);
            CHECK(!signature.instance && signature.result == Type{Kind::I32});
            CHECK(signature.parameters == std::vector<Type>{Type{Kind::ByRef}});
            ++accepted;
        } else {
            // Unmanaged Cdecl remains outside the managed projection.
            CHECK(bytes == std::vector<uint8_t>({1, 1, 8, 8}));
            rejects(5, [&] { module.standalone(token); });
            ++unsupported;
        }
    }
    CHECK(four && accepted == 6 && unsupported == 1 && locals > 0);
    const auto range = module.tables.blob(module.tables.get(17, four & 0xffffffu, 0));
    const auto variant = [&](std::vector<uint8_t> payload, int32_t status) {
        CHECK(payload.size() == range.size);
        auto bytes = module.image.bytes;
        std::copy(payload.begin(), payload.end(), bytes.data() + range.offset);
        const auto image = md::parse_image(bytes.data(), bytes.size());
        const Module changed(image);
        if (status) {
            rejects(status, [&] { changed.standalone(four); });
        } else {
            const auto sig = changed.standalone(four);
            CHECK(!sig.instance && sig.result == Type{Kind::I32});
            CHECK((sig.parameters == std::vector<Type>{{Kind::I32}, {Kind::I32, 9}, {Kind::I32}, {Kind::I32}}));
        }
    };
    variant({0x20, 4, 8, 8, 8, 8, 8}, 5); // implicit this
    variant({0x60, 4, 8, 8, 8, 8, 8}, 5); // explicit this
    variant({5, 3, 8, 8, 0x41, 8, 8}, 5); // vararg sentinel
    variant({9, 4, 8, 8, 8, 8, 8}, 5); // extensible unmanaged convention
    variant({0, 4, 8, 8, 9, 8, 8}, 0); // UInt32 keeps its element identity
    variant({0, 3, 8, 8, 0x41, 8, 8}, 3); // sentinel in default signature
    variant({0, 3, 8, 8, 8, 8, 8}, 3); // trailing input
    variant({0, 5, 8, 8, 8, 8, 8}, 3); // truncated input
    variant({0, 4, 8, 1, 8, 8, 8}, 3); // void parameter
    variant({0, 0x80, 3, 8, 8, 8, 8}, 3); // non-canonical count
    variant({0x40, 4, 8, 8, 8, 8, 8}, 3); // explicit without has-this
    variant({0x10, 1, 3, 8, 8, 8, 8}, 3); // generic call-site header
    variant({1, 4, 8, 8, 8, 8, 0xff}, 3); // invalid despite unsupported convention
    variant({0, 3, 0x11, 0, 8, 8, 8}, 3); // nil type token
    std::cout << "calli: 6 managed, 1 unsupported, 14 variants and token checks OK\n";
}

void check_wide_fields(const Module& module) {
    const auto numbers = module.type(find(module, "NumericFields"));
    const auto nested = module.type(find(module, "NestedNumbers"));
    const auto open = find(module, "Open`1");
    const auto open_object = find(module, "OpenObject`1");
    const auto sequential = find(module, "SequentialObject");
    const auto explicit_layout = find(module, "ExplicitObject");
    const auto base = find(module, "WideBase");
    const auto derived = find(module, "WideObject");
    CHECK(!allowed_instance(module, base) && allowed_instance(module, derived));
    CHECK(module.classes.at(derived).base == base);
    size_t checked = 0;
    for (const auto& entry : module.owners) {
        const auto token = entry.first;
        if ((token >> 24) != 4) continue;
        const auto name = module.tables.string(module.tables.get(4, token & 0xffffffu, 1));
        if (entry.second == numbers.token) {
            const auto field = module.field(token);
            CHECK(!field.is_static && field.owner == numbers.token);
            CHECK(((name == "Signed" || name == "Unsigned") && field.type.kind == Kind::I64) ||
                  (name == "Single" && field.type.kind == Kind::F32) ||
                  (name == "Double" && field.type.kind == Kind::F64));
        } else if (entry.second == nested.token) {
            CHECK(module.field(token).type == numbers);
        } else if (entry.second == open && name == "Wide") {
            rejects(5, [&] { module.field(token); });
        } else if (entry.second == open_object || entry.second == sequential ||
                   entry.second == explicit_layout) {
            rejects(5, [&] { module.field(token); });
        } else if (name == "Hidden" && (entry.second == base || entry.second == derived)) {
            const auto field = module.field(token);
            CHECK(field.owner == entry.second && !field.is_static);
            CHECK(field.type.kind == (entry.second == base ? Kind::I64 : Kind::F64));
        } else {
            continue;
        }
        ++checked;
    }
    CHECK(checked == 11);
}

void check_generics(const Module& module) {
    const Type i32{Kind::I32}, text{Kind::String};
    const auto point = module.type(find(module, "Point"));
    const auto& tables = module.tables;
    const std::vector<Type> mixed{i32, text};
    uint32_t direct = 0, forward = 0, reversed = 0, constraint = 0, address = 0, instance = 0;
    for (uint32_t row = 1; row <= tables.count(43); ++row) {
        const auto target = tables.get(43, row, 0);
        if (target & 1u) continue; // framework MemberRef
        const auto& method = module.image.methods.at((target >> 1) - 1);
        const auto token = 0x2b000000u | row;
        const auto range = tables.blob(tables.get(43, row, 1));
        const auto* data = module.image.bytes.data() + range.offset;
        if (method.type == "InstanceGeneric") {
            rejects(5, [&] { close_method(module, token); });
            ++instance;
            continue;
        }
        if (method.type != "GenericCases") continue;
        const bool nested = method.name == "Second" && range.size == 6;
        const auto result = nested ? close_method(module, token, mixed) : close_method(module, token);
        CHECK(result.method == method.token && !result.signature.instance);
        CHECK(result.locals.size() == method.local_count);
        CHECK(closed_locals(module, method, result.arguments, result.declaring_arguments) == result.locals);
        if (method.name == "Second") {
            if (nested) {
                CHECK((result.arguments == std::vector<Type>{text, i32}));
                rejects(3, [&] { close_method(module, token); });
                rejects(3, [&] { close_method(module, token, {i32}); });
                rejects(5, [&] { close_method(module, token, {i32, {Kind::ByRef}}); });
                rejects(7, [&] { close_method(module, token, std::vector<Type>(65, i32)); });
                ++reversed;
            } else {
                CHECK(range.size == 4 && data[0] == 10 && data[1] == 2);
                const auto scalar = [&](uint8_t tag) {
                    CHECK(tag == 8 || tag == 14);
                    return tag == 8 ? i32 : text;
                };
                CHECK((result.arguments == std::vector<Type>{scalar(data[2]), scalar(data[3])}));
                CHECK(module.signature(token).parameters == result.arguments);
                ++direct;
            }
            CHECK(result.signature.parameters == result.arguments);
            CHECK(result.signature.result == result.arguments.at(1));
            CHECK(result.locals.at(0) == result.arguments.at(0));
            CHECK(result.locals.at(1) == result.arguments.at(1));
        } else if (method.name == "Forward") {
            CHECK(result.arguments == mixed && result.signature.result == i32);
            ++forward;
        } else if (method.name == "Constrained") {
            CHECK(result.signature.result == i32 && range.size == 3 && data[2] == 8);
            auto bytes = module.image.bytes;
            bytes.at(range.offset + 2) = 14; // string violates where T : struct
            const auto image = md::parse_image(bytes.data(), bytes.size());
            rejects(5, [&] { close_method(Module(image), token); });
            ++constraint;
        } else if (method.name == "Address") {
            const Type expected{Kind::StructAddress, point.token};
            CHECK(result.arguments == std::vector<Type>{point});
            CHECK(result.signature.result == expected);
            CHECK(result.signature.parameters == std::vector<Type>{expected});
            ++address;
        }
    }
    CHECK(direct == 3 && forward == 1 && reversed == 1 && constraint == 1 && address == 1 && instance == 1);
    uint32_t vars = 0;
    for (uint32_t row = 1; row <= tables.count(27); ++row) {
        const auto range = tables.blob(tables.get(27, row, 0));
        const auto* data = module.image.bytes.data() + range.offset;
        if (range.size == 2 && data[0] == 0x1e) {
            const auto token = 0x1b000000u | row;
            CHECK(closed_type(module, token, mixed) == mixed.at(data[1]));
            rejects(3, [&] { closed_type(module, token, {}); });
            vars |= 1u << data[1];
        }
    }
    CHECK(vars == 3);
    CHECK(closed_type(module, point.token, mixed) == point);
    rejects(3, [&] { close_method(module, 0x06000001u); });
    std::cout << "closed generic arguments, slots, forwarded !!n and constraints OK\n";
}

void check_delegate_arrays(const Module& module) {
    const auto owner = find(module, "ArrayCases");
    unsigned checked = 0;
    for (const auto& entry : module.owners) {
        if (entry.second != owner) continue;
        const auto token = entry.first;
        if ((token >> 24) == 4) {
            rejects(5, [&] { module.field(token); });
        } else {
            const auto& method = module.image.methods.at((token & 0xffffffu) - 1);
            if (method.name == "Locals") {
                const auto locals = module.locals(method);
                CHECK(locals.at(0) == Type{Kind::DelegateArray});
                CHECK(locals.at(1) == Type{Kind::Array});
            } else if (method.name == "Concrete" || method.name == "Multicast") {
                rejects(5, [&] { module.locals(method); });
            } else {
                rejects(5, [&] { module.signature(token); });
            }
        }
        ++checked;
    }
    CHECK(checked == 6);
}

void check_struct_arrays_and_pointers(const Module& module) {
    const Type points{Kind::StructArray, find(module, "Point")};
    const Type pairs{Kind::StructArray, find(module, "Pair")};
    const auto array_owner = find(module, "StructArrays");
    const auto pointers = find(module, "IndirectCalls");
    const auto native = Type{Kind::FunctionLocal};
    CHECK(module.assignable(points, points) && !module.assignable(points, pairs));
    CHECK(!module.assignable(points, {Kind::Array}) && !module.assignable({Kind::Object}, points));
    unsigned checked = 0;
    for (const auto& entry : module.owners) {
        if (entry.second != array_owner && entry.second != pointers) continue;
        const auto token = entry.first;
        if ((token >> 24) == 4 && entry.second == pointers) {
            rejects(5, [&] { module.field(token); }, "IndirectCalls.Stored");
        } else if ((token >> 24) == 4) {
            const auto field = module.field(token);
            CHECK(field.is_static && !field.read_only && field.owner == array_owner);
            CHECK(field.type == points && field.type != pairs);
            // The static class may hold an exact value vector, but it cannot
            // acquire an instance field by changing only the storage flag.
            auto instance = module.image.bytes;
            instance.at(module.tables.offset(4, token & 0xffffffu, 0)) ^= 0x10;
            const auto changed = md::parse_image(instance.data(), instance.size());
            rejects(5, [&] { Module(changed).field(token); }, "StructArrays.Stored instance");
        } else {
            const auto& method = module.image.methods.at((token & 0xffffffu) - 1);
            if (entry.second == array_owner) {
                const auto signature = module.signature(token);
                CHECK(signature.result == points);
                CHECK((signature.parameters == std::vector<Type>{points, pairs}));
                const auto locals = module.locals(method);
                CHECK(locals.at(0) == points && locals.at(1) == pairs);
            } else if (method.name == "Local") {
                CHECK(module.locals(method).at(0) == native);
            } else if (method.name == "Wide" || method.name == "Four") {
                const auto pointer = module.locals(method).at(0);
                CHECK(pointer.kind == Kind::FunctionLocal && pointer.token != 0);
                const auto sig = module.signature(token);
                CHECK(!sig.instance && sig.parameters.size() == 1);
                CHECK(sig.result == Type{method.name == "Four" ? Kind::I32 : Kind::I64});
                const auto parameter = sig.parameters[0];
                CHECK(parameter.kind == Kind::FunctionLocal && parameter.token != 0);
                const auto count = method.name == "Four" ? 7u : 4u;
                const auto& bytes = module.image.bytes;
                CHECK(pointer.token <= bytes.size() && count <= bytes.size() - pointer.token);
                CHECK(parameter.token <= bytes.size() && count <= bytes.size() - parameter.token);
                CHECK(std::equal(bytes.begin() + pointer.token, bytes.begin() + pointer.token + count,
                                 bytes.begin() + parameter.token));
            } else if (method.name == "Native") {
                rejects(5, [&] { module.locals(method); });
                rejects(5, [&] { module.signature(token); });
            } else {
                continue;
            }
        }
        ++checked;
    }
    CHECK(checked == 7);
}

void check_generic_owner(const Module& module) {
    const auto& tables = module.tables;
    const auto owner = find(module, "Owner`1");
    const Type i32{Kind::I32}, text{Kind::String};
    const Type point = module.type(find(module, "Point"));
    const Type points{Kind::StructArray, point.token};
    uint32_t identities = 0;
    unsigned checked = 0;
    for (uint32_t row = 1; row <= tables.count(10); ++row) {
        const auto name = tables.string(tables.get(10, row, 1));
        if (name != "Identity" && name != "Items") continue;
        const auto token = 0x0a000000u | row;
        const auto closed = close_method(module, token);
        CHECK(module.owners.at(closed.method) == owner && closed.arguments.empty());
        CHECK(closed.declaring_arguments.size() == 1 && !closed.signature.instance);
        const auto type = closed.declaring_arguments.front();
        if (name == "Identity") {
            CHECK(type == i32 || type == text);
            CHECK(closed.signature.result == type && closed.locals.at(0) == type);
            identities |= type == i32 ? 1u : 2u;
        } else {
            CHECK(type == point && closed.signature.result == points);
        }
        CHECK(closed.signature.parameters == std::vector<Type>{closed.signature.result});
        CHECK(module.signature(token).result == closed.signature.result);
        ++checked;
    }
    CHECK(identities == 3 && checked == 3);
    for (uint32_t row = 1; row <= tables.count(43); ++row) {
        const auto target = tables.get(43, row, 0);
        if (!(target & 1u)) continue;
        const auto name = tables.string(tables.get(10, target >> 1, 1));
        if (name != "Forward" && name != "Select") continue;
        const auto token = 0x2b000000u | row;
        const auto range = tables.blob(tables.get(43, row, 1));
        const bool forwarded = range.size == 4;
        const auto closed = forwarded ? close_method(module, token, {text}, {point})
                                      : close_method(module, token);
        CHECK(module.owners.at(closed.method) == owner);
        const auto first = name == "Forward" || forwarded ? text : i32;
        const auto second = forwarded ? point : name == "Forward" ? i32 : text;
        CHECK(closed.declaring_arguments == std::vector<Type>{first});
        CHECK(closed.arguments == std::vector<Type>{second});
        CHECK((closed.signature.parameters == std::vector<Type>{first, second}));
        CHECK(closed.signature.result == (name == "Forward" ? first : second));
        if (name == "Select") {
            CHECK(closed.locals.at(0) == first && closed.locals.at(1) == second);
            const auto& method = module.image.methods.at((closed.method & 0xffffffu) - 1);
            CHECK(closed_locals(module, method, {second}, {first}) == closed.locals);
            rejects(5, [&] { closed_locals(module, method, {}, {first}); });
            rejects(5, [&] { closed_locals(module, method, {second}, {}); });
            rejects(5, [&] { closed_locals(module, method, {{Kind::TypedRef}}, {first}); });
            rejects(5, [&] { closed_locals(module, method, {second}, {{Kind::TypedRefAddress}}); });
            rejects(7, [&] { closed_locals(module, method, std::vector<Type>(65, i32), {first}); });
        }
        if (forwarded) {
            rejects(3, [&] { close_method(module, token, {}, {point}); });
            rejects(3, [&] { close_method(module, token, {text}, {}); });
        } else {
            CHECK(module.signature(token).result == closed.signature.result);
        }
        ++checked;
    }
    CHECK(checked == 6);
    for (uint32_t row = 1; row <= tables.count(27); ++row) {
        const auto range = tables.blob(tables.get(27, row, 0));
        const auto* data = module.image.bytes.data() + range.offset;
        if (range.size != 2 || data[0] != 0x13 || data[1] != 0) continue;
        const auto token = 0x1b000000u | row;
        CHECK(closed_type(module, token, {text}, {point}) == point);
        rejects(3, [&] { closed_type(module, token, {text}); });
        rejects(7, [&] { closed_type(module, token, {}, std::vector<Type>(65, text)); });
        return;
    }
    throw std::runtime_error("missing !0 TypeSpec");
}

void check_initializer(const Module& module) {
    const Type i32{Kind::I32}, text{Kind::String};
    const auto init = module.classes.at(find(module, "Storage`2")).initializer;
    CHECK(init != 0);
    for (const auto& args : {std::vector<Type>{i32, text}, std::vector<Type>{text, i32}}) {
        const auto closed = close_initializer(module, init, args);
        CHECK(closed.method == init && closed.arguments.empty() && closed.declaring_arguments == args);
        CHECK(closed.signature.result.kind == Kind::Void && closed.signature.parameters.empty());
        CHECK(!closed.signature.instance && closed.locals.at(0) == args[0] && closed.locals.at(1) == args[1]);
        for (const auto arg : args) {
            CHECK(generic_argument_type(module, generic_argument_node(module, arg)) == arg);
        }
    }
    rejects(3, [&] { close_initializer(module, init, {i32}); });
    rejects(3, [&] { close_initializer(module, init, {i32, text, i32}); });
    rejects(3, [&] { close_initializer(module, 0x06000001u, {i32, text}); });
    rejects(5, [&] { close_initializer(module, init, {i32, {Kind::ByRef}}); });
    rejects(7, [&] { close_initializer(module, init, std::vector<Type>(65, i32)); });
}

void check_nested_calls(const Module& module) {
    const auto& tables = module.tables;
    const Type i32{Kind::I32}, text{Kind::String};
    const Type point = module.type(find(module, "Point"));
    const Type object = module.type(find(module, "WideObject"));
    uint32_t project = 0, take = 0;
    for (uint32_t row = 1; row <= tables.count(43); ++row) {
        const auto target = tables.get(43, row, 0);
        if ((target & 1u) && tables.string(tables.get(10, target >> 1, 1)) == "Project") {
            CHECK(!project);
            project = 0x2b000000u | row;
        }
    }
    for (uint32_t row = 1; row <= tables.count(10); ++row) {
        if (tables.string(tables.get(10, row, 1)) == "Take") {
            CHECK(!take);
            take = 0x0a000000u | row;
        }
    }
    CHECK(project && take);
    const auto middle = close_method(module, project, {point, object}, {i32, text});
    CHECK((middle.declaring_arguments == std::vector<Type>{text, point}));
    CHECK((middle.arguments == std::vector<Type>{object, i32}));
    CHECK((middle.signature.parameters == std::vector<Type>{text, point, object, i32}));
    CHECK(middle.signature.result == i32 && middle.locals.at(0) == text && middle.locals.at(1) == i32);
    const auto last = close_method(module, take, middle.arguments, middle.declaring_arguments);
    CHECK((last.declaring_arguments == std::vector<Type>{i32, text}));
    CHECK(last.arguments.empty() && last.signature.parameters == last.declaring_arguments);
    CHECK(last.signature.result == i32);
    rejects(3, [&] { close_method(module, project, {point}, {i32, text}); });
    rejects(3, [&] { close_method(module, project, {point, object}, {i32}); });
    rejects(3, [&] { close_method(module, take, {object}, {text, point}); });
}

void check_array_arguments(const Module& module) {
    const auto& tables = module.tables;
    const Type words{Kind::Array};
    const Type points{Kind::StructArray, find(module, "Point")};
    const Type strings{Kind::StringArray};
    const Type doubles{Kind::DoubleArray};
    const Type booleans{Kind::BooleanArray};
    for (const auto type : {words, points, strings, doubles, booleans}) {
        const auto node = generic_argument_node(module, type);
        CHECK(node.kind == md::ElementType::SzArray && node.children.size() == 1);
        CHECK(generic_argument_type(module, node) == type);
    }
    rejects(5, [&] { generic_argument_node(module, {Kind::StructArray, find(module, "WideObject")}); });
    rejects(5, [&] { generic_argument_node(module, {Kind::DelegateArray}); });
    uint32_t nested = 0;
    unsigned saved = 0, rejected = 0, relayed = 0;
    for (uint32_t row = 1; row <= tables.count(43); ++row) {
        const auto token = 0x2b000000u | row;
        const auto target = tables.get(43, row, 0);
        if (target & 1u) {
            if (tables.string(tables.get(10, target >> 1, 1)) == "ReturnFirst") {
                CHECK(!nested);
                nested = token;
            }
            continue;
        }
        const auto& method = module.image.methods.at((target >> 1) - 1);
        if (method.type != "ArrayMethods" || method.name != "Saved") continue;
        const auto spec = md::read_method_spec(module.pe, tables, token);
        const auto element = spec.arguments.at(0).children.at(0).kind;
        if (element == md::ElementType::SzArray) {
            rejects(5, [&] { close_method(module, token); });
            ++rejected;
            continue;
        }
        const auto check_saved = [&](const Module& source, Type expected) {
            const auto closed = close_method(source, token);
            CHECK(closed.arguments == std::vector<Type>{expected});
            CHECK(closed.signature.parameters == closed.arguments && closed.signature.result == expected);
            CHECK(closed.locals.at(0) == expected);
        };
        if (element == md::ElementType::String) {
            // Keep the original string[] as a control for the other element types.
            auto bytes = module.image.bytes;
            const auto offset = spec.arguments.at(0).children.at(0).file_offset;
            CHECK(bytes.at(offset) == 0x0e);
            bytes.at(offset) = 0x0d; // double[]
            const auto other = md::parse_image(bytes.data(), bytes.size());
            check_saved(Module(other), doubles);
            saved |= 8u;
            bytes.at(offset) = 0x02; // bool[]
            const auto boolean_image = md::parse_image(bytes.data(), bytes.size());
            check_saved(Module(boolean_image), booleans);
            saved |= 16u;
            for (const auto tag : {0x18, 0x19}) { // nint[] and nuint[]
                bytes.at(offset) = static_cast<uint8_t>(tag);
                const auto image = md::parse_image(bytes.data(), bytes.size());
                const Module invalid(image);
                CHECK(rejects(5, [&] { close_method(invalid, token); }) == spec.arguments.at(0).file_offset);
                ++rejected;
            }
        }
        CHECK(element == md::ElementType::String || element == md::ElementType::I4 ||
              element == md::ElementType::ValueType);
        const auto type = element == md::ElementType::String ? strings :
                          element == md::ElementType::I4 ? words : points;
        check_saved(module, type);
        saved |= type == words ? 1u : type == points ? 2u : 4u;
    }
    CHECK(nested && saved == 31 && rejected == 3);
    for (uint32_t row = 1; row <= tables.count(43); ++row) {
        const auto target = tables.get(43, row, 0);
        if (!(target & 1u) || tables.string(tables.get(10, target >> 1, 1)) != "Relay") continue;
        const auto closed = close_method(module, 0x2b000000u | row);
        const auto first = closed.declaring_arguments.at(0);
        const auto last = closed.arguments.at(0);
        CHECK((first == words && last == points) || (first == points && last == words));
        CHECK((closed.signature.parameters == std::vector<Type>{first, last}));
        CHECK(closed.signature.result == last && closed.locals.at(0) == first && closed.locals.at(1) == last);
        const auto forwarded = close_method(module, nested, closed.arguments, closed.declaring_arguments);
        CHECK(forwarded.declaring_arguments == closed.arguments);
        CHECK(forwarded.arguments == closed.declaring_arguments);
        CHECK((forwarded.signature.parameters == std::vector<Type>{last, first}));
        CHECK(forwarded.signature.result == last);
        relayed |= first == words ? 1u : 2u;
    }
    CHECK(relayed == 3);
}

void verify(const Image& image, std::istream& reference) {
    const Module module(image);
    compare(module, reference);
    check_native_integers(module);
    check_local_references(module);
    check_extended_slots(module);
    check_buffers(module);
    check_projection_slots(module);
    check_format_slots(module);
    check_runtime_slots(module);
    check_variable_slots(module);
    check_framework_slots(module);
    check_task_slots(module);
    check_async_slots(module);
    check_literal_reflection_slots(module);
    check_byte_slots(module);
    check_framework21_slots(module);
    check_listener_slots(module);
    check_array_arguments(module);
    check_calli(module);
    check_wide_fields(module);
    check_generics(module);
    check_delegate_arrays(module);
    check_struct_arrays_and_pointers(module);
    check_generic_owner(module);
    check_initializer(module);
    check_nested_calls(module);
    std::cout << "two declaring and two method arguments, nested calls and .cctor locals OK\n";
    std::cout << "local !n / !!n scopes, struct arrays and exact function pointer locals OK\n";
    const auto point = module.type(find(module, "Point"));
    const auto pair = module.type(find(module, "Pair"));
    const auto contract = module.type(find(module, "IDefault"));
    CHECK(point.kind == Kind::Struct && pair.kind == Kind::Struct && point != pair);
    CHECK(contract.kind == Kind::Object && module.classes.at(contract.token).is_interface);
    CHECK(module.classes.at(point.token).value_type && !allowed_instance(module, point.token));
    CHECK(!module.assignable(contract, point) && !module.assignable({Kind::Object}, point));
    const Type address{Kind::StructAddress, point.token};
    CHECK(module.assignable(point, point) && module.assignable(address, address));
    CHECK(!module.assignable(point, pair) && !module.assignable(address, point));
    CHECK(!module.assignable(address, {Kind::StructAddress, pair.token}));
    CHECK(!module.assignable({Kind::F32}, {Kind::F64}));
    rejects(5, [&] { module.type(find(module, "Open`1")); });
    rejects(5, [&] { module.type(find(module, "State")); });
    const auto base = module.classes.at(point.token).base;
    const auto assembly = module.tables.get(1, base & 0xffffffu, 0) >> 2;
    const auto key = module.tables.blob(module.tables.get(35, assembly, 5));
    CHECK(key.size == 8);
    auto bytes = image.bytes;
    bytes.at(key.offset) ^= 1;
    const auto other = md::parse_image(bytes.data(), bytes.size());
    rejects(5, [&] { Module(other).type(point.token); });

    const auto invalid = find(module, "Unsupported");
    uint32_t methods = 0, fields = 0, mismatches = 0, signature_rejections = 0;
    for (const auto& entry : module.owners) {
        const auto token = entry.first;
        const auto owner = entry.second;
        if (owner == invalid && (token >> 24) == 4) {
            const auto field = module.field(token);
            const auto row = token & 0xffffffu;
            const auto name = module.tables.string(module.tables.get(4, row, 1));
            CHECK(field.is_static && field.owner == owner && !field.read_only);
            CHECK((name == "Wide" && field.type.kind == Kind::I64) ||
                  (name == "Real" && field.type.kind == Kind::F32) ||
                  (name == "Precise" && field.type.kind == Kind::F64));
            // Unsupported is a static class. Its abstract sealed owner cannot
            // acquire an instance slot by changing only the field flags.
            auto instance = image.bytes;
            instance.at(module.tables.offset(4, row, 0)) ^= 0x10;
            const auto changed = md::parse_image(instance.data(), instance.size());
            rejects(5, [&] { Module(changed).field(token); });
            ++fields;
        } else if (owner == invalid) {
            const auto& method = module.image.methods.at((token & 0xffffffu) - 1);
            if (method.name == "WideAddress" || method.name == "SingleAddress") {
                const auto sig = module.signature(token);
                const auto element = method.name == "WideAddress" ? md::ElementType::I8 : md::ElementType::R4;
                const Type expected{Kind::NativeAddress, static_cast<uint32_t>(element)};
                CHECK(!sig.instance && sig.result.kind == Kind::Void && sig.parameters == std::vector<Type>{expected});
                if (element == md::ElementType::I8) {
                    auto changed = image.bytes;
                    CHECK(method.signature_size == 5 && changed.at(method.signature_offset + 4) == 0x0a);
                    changed.at(method.signature_offset + 4) = 0x0b;
                    const auto other_image = md::parse_image(changed.data(), changed.size());
                    const auto other_sig = Module(other_image).signature(token);
                    const Type unsigned_type{Kind::NativeAddress, static_cast<uint32_t>(md::ElementType::U8)};
                    CHECK(other_sig.parameters == std::vector<Type>{unsigned_type});
                    CHECK(other_sig.parameters != sig.parameters);
                }
            } else if (method.name == "Closed") {
                const auto definition = find(module, "Open`1");
                const auto project = [&](const Module& source, md::ElementType element) {
                    const auto sig = source.signature(token);
                    CHECK(!sig.instance && sig.result == Type{} && sig.parameters.size() == 1);
                    const auto type = sig.parameters.front();
                    CHECK(type.kind == Kind::Struct && type.token != definition);
                    const auto node = generic_argument_node(source, type);
                    CHECK(node.kind == md::ElementType::GenericInst && node.children.size() == 2);
                    CHECK(node.children[0].kind == md::ElementType::ValueType &&
                          node.children[0].type_token == definition && node.children[1].kind == element);
                    CHECK(generic_argument_type(source, node) == type);
                    return type;
                };
                const auto original = project(module, md::ElementType::I4);
                auto changed = image.bytes;
                const auto first = method.signature_offset + 3;
                const auto last = method.signature_offset + method.signature_size - 1;
                CHECK(changed.at(first) == 0x15 && changed.at(first + 1) == 0x11 && changed.at(last) == 8);
                changed.at(last) = 9; // Open<UInt32> must retain its own closed identity.
                const auto alternate = md::parse_image(changed.data(), changed.size());
                CHECK(project(Module(alternate), md::ElementType::U4) != original);
                changed.at(last) = 0x18; // Native integer arguments are outside this projection.
                const auto native = md::parse_image(changed.data(), changed.size());
                CHECK(rejects(5, [&] { Module(native).signature(token); }, method.name) == last);
                ++signature_rejections;
                changed.at(last) = 8;
                changed.at(first + 1) = 0x12; // CLASS must not describe the same value type.
                const auto invalid_class = md::parse_image(changed.data(), changed.size());
                CHECK(rejects(5, [&] { Module(invalid_class).signature(token); }, method.name) == first);
                ++signature_rejections;
                CHECK(project(module, md::ElementType::I4) == original);
            } else if (method.name == "Rectangular" || method.name == "Enumeration") {
                const bool matrix = method.name == "Rectangular";
                const auto sig = module.signature(token);
                CHECK(!sig.instance && sig.result == Type{} && sig.parameters.size() == 1);
                const Type parameter = sig.parameters.front();
                auto changed = image.bytes;
                if (matrix) {
                    CHECK(parameter.kind == Kind::StructArray && struct_matrix_rank(parameter) == 2);
                    CHECK(struct_element_token(parameter) == point.token);
                    // Retain the element and rank, change only the last encoded
                    // lower bound from zero to one in a separate image.
                    CHECK(method.signature_size >= 11 && changed.at(method.signature_offset + 3) == 0x14);
                    const auto last = method.signature_offset + method.signature_size - 1;
                    CHECK(changed.at(last) == 0);
                    changed.at(last) = 2;
                } else {
                    CHECK((parameter == Type{Kind::I32, find(module, "State")}));
                    // A CLASS signature must not project the same local enum.
                    CHECK(method.signature_size >= 5 && changed.at(method.signature_offset + 3) == 0x11);
                    changed.at(method.signature_offset + 3) = 0x12;
                }
                const auto altered = md::parse_image(changed.data(), changed.size());
                const Module invalid_signature(altered);
                const auto offset = rejects(matrix ? 5 : 3, [&] { invalid_signature.signature(token); }, method.name);
                CHECK(offset == method.signature_offset + 3);
                CHECK(module.signature(token).parameters == sig.parameters);
                ++signature_rejections;
            } else {
                CHECK(method.name == "WideArray" || method.name == "RealMatrix" || method.name == "EnumMatrix");
                rejects(5, [&] { module.signature(token); }, method.name);
                ++signature_rejections;
            }
            ++methods;
        } else if (owner == pair.token) {
            // Each nested Point field is a VALUETYPE. Preserve its coded
            // token but flip the kind to CLASS in a separate image.
            const auto range = module.tables.blob(module.tables.get(4, token & 0xffffffu, 2));
            auto changed = image.bytes;
            CHECK(changed.at(range.offset + 1) == 0x11);
            changed.at(range.offset + 1) = 0x12;
            const auto bad = md::parse_image(changed.data(), changed.size());
            rejects(3, [&] { Module(bad).field(token); });
            ++mismatches;
        }
    }
    CHECK(methods == 8 && fields == 3 && mismatches == 2 && signature_rejections == 7);
    std::cout << "matrix, enum and closed struct parameter identities, 7 signature rejections OK\n";
    std::cout << "15 methods and 7 fields match .NET reflection, wide field and layout checks OK\n";
}

}  // namespace

int main(int argc, char** argv) try {
    CHECK(argc == 3);
    std::ifstream dll(argv[1], std::ios::binary);
    std::ifstream rows(argv[2]);
    CHECK(dll && rows);
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{dll}, {});
    verify(md::parse_image(bytes.data(), bytes.size()), rows);
    return 0;
} catch (const md::ParseError& error) {
    std::cerr << error.status << " at " << error.offset << ' ' << error.reason << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
