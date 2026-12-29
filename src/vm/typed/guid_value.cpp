#if defined(_WIN32) && !defined(_CRT_RAND_S)
#define _CRT_RAND_S
#endif
#include "vm/typed/guid_value.h"
#include "vm/typed/exception_catalog.h"

#include "vm/typed/storage.h"
#include "vm/typed/strings.h"

#include <chrono>
#include <cstdlib>
#include <cstring>

#if defined(__EMSCRIPTEN__)
#include <emscripten.h>
EM_JS(int, novaclr_guid_random, (uint8_t* dest), {
    try {
        const data = HEAPU8.subarray(dest, dest + 16);
        if (typeof globalThis.crypto === "object" && globalThis.crypto.getRandomValues) {
            globalThis.crypto.getRandomValues(data);
        } else if (typeof require === "function") {
            require("crypto").randomFillSync(data);
        } else return 0;
        return 1;
    } catch (e) { return 0; }
});
#elif defined(__unix__) || defined(__APPLE__)
#include <unistd.h>
#endif

namespace novaclr::vm::typed {
namespace {
using Guid = bcl::net10::Guid;
using Status = bcl::net10::GuidStatus;
using View = std::u16string_view;

// Static Guid values from the .NET 10 public SymbolStore contract.
struct SymbolGuid {
    std::string_view owner, name;
    View value;
};
constexpr SymbolGuid symbol_guids[] = {
    {"SymDocumentType", "Text", u"5a869d0b-6611-11d3-bd2a-0000f80849bd"},
    {"SymLanguageType", "C", u"63a08714-fc37-11d2-904c-00c04fa302a1"},
    {"SymLanguageType", "CPlusPlus", u"3a12d0b7-c26c-11d0-b442-00a0244a1dd2"},
    {"SymLanguageType", "CSharp", u"3f5162f8-07c6-11d3-9053-00c04fa302a1"},
    {"SymLanguageType", "Basic", u"3a12d0b8-c26c-11d0-b442-00a0244a1dd2"},
    {"SymLanguageType", "Java", u"3a12d0b4-c26c-11d0-b442-00a0244a1dd2"},
    {"SymLanguageType", "Cobol", u"af046cd1-d0e1-11d2-977c-00a0c9b4d50c"},
    {"SymLanguageType", "Pascal", u"af046cd2-d0e1-11d2-977c-00a0c9b4d50c"},
    {"SymLanguageType", "ILAssembly", u"af046cd3-d0e1-11d2-977c-00a0c9b4d50c"},
    {"SymLanguageType", "JScript", u"3a12d0b6-c26c-11d0-b442-00a0244a1dd2"},
    {"SymLanguageType", "SMC", u"0d9b9f7b-6611-11d3-bd2a-0000f80849bd"},
    {"SymLanguageType", "MCPlusPlus", u"4b35fde8-07c6-11d3-9053-00c04fa302a1"},
    {"SymLanguageVendor", "Microsoft", u"994b45c4-e6e9-11d2-903f-00c04fa302a1"},
};

// Legacy native op IDs preserve numeric values for remaining unmigrated
// Guid parsing, formatting, generation, and XmlConvert operations. Core
// constructors, byte serialization, comparison, equality, relational
// operators, Version/Variant, AllBitsSet, and GetHashCode execute original
// .NET 10.0.14 CoreLib IL via LinkedGuid.
enum class Op : uint32_t {
    Ctor = 0, Parse = 4, TryParse = 5, ParseExact = 6, TryParseExact = 7,
    Format = 10, TryFormat = 11, New = 20, Version7 = 21, XmlParse = 22
};

enum Tag : uint8_t {
    End, Void = 1, Bool = 2, Byte = 5, Short = 6, UShort = 7, Int = 8, UInt = 9,
    String = 14, Id = 17, Provider = 18, Object = 28, Array, CharView, ByteView,
    CharTarget, ByteTarget, CountOut, GuidOut, Timestamp
};
struct SignatureRow {
    std::string_view name;
    Op op;
    bool instance;
    Tag result;
    Tag args[11] = {};
};

constexpr SignatureRow methods[] = {
    {".ctor", Op::Ctor, true, Void, {String}},
    {"NewGuid", Op::New, false, Id},
    {"CreateVersion7", Op::Version7, false, Id},
    {"CreateVersion7", Op::Version7, false, Id, {Timestamp}},
    {"Parse", Op::Parse, false, Id, {String}},
    {"Parse", Op::Parse, false, Id, {CharView}},
    {"Parse", Op::Parse, false, Id, {ByteView}},
    {"Parse", Op::Parse, false, Id, {String, Provider}},
    {"Parse", Op::Parse, false, Id, {CharView, Provider}},
    {"Parse", Op::Parse, false, Id, {ByteView, Provider}},
    {"TryParse", Op::TryParse, false, Bool, {String, GuidOut}},
    {"TryParse", Op::TryParse, false, Bool, {ByteView, GuidOut}},
    {"TryParse", Op::TryParse, false, Bool, {CharView, GuidOut}},
    {"TryParse", Op::TryParse, false, Bool, {String, Provider, GuidOut}},
    {"TryParse", Op::TryParse, false, Bool, {CharView, Provider, GuidOut}},
    {"TryParse", Op::TryParse, false, Bool, {ByteView, Provider, GuidOut}},
    {"ParseExact", Op::ParseExact, false, Id, {String, String}},
    {"ParseExact", Op::ParseExact, false, Id, {CharView, CharView}},
    {"TryParseExact", Op::TryParseExact, false, Bool, {String, String, GuidOut}},
    {"TryParseExact", Op::TryParseExact, false, Bool, {CharView, CharView, GuidOut}},
    {"ToString", Op::Format, true, String},
    {"ToString", Op::Format, true, String, {String}},
    {"ToString", Op::Format, true, String, {String, Provider}},
    {"TryFormat", Op::TryFormat, true, Bool, {CharTarget, CountOut, CharView}},
    {"TryFormat", Op::TryFormat, true, Bool, {ByteTarget, CountOut, CharView}}
};

Type stack_type(Tag tag) {
    switch (tag) {
    case Void: return {};
    case Id: return {Kind::GuidValue};
    case Array: return {Kind::ByteArray};
    case CharView: return {Kind::ReadOnlyCharSpan};
    case ByteView: return {Kind::ReadOnlyByteSpan};
    case CharTarget: return {Kind::CharSpan};
    case ByteTarget: return {Kind::ByteSpan};
    case CountOut: return {Kind::ByRef};
    case GuidOut: return {Kind::GuidAddress};
    case Timestamp: return {Kind::DateTimeOffset};
    case String: return {Kind::String};
    case Object: return {Kind::Object};
    case Provider: return {Kind::InvariantCulture};
    default: return {Kind::I32};
    }
}

bool match(Shape& sig, Tag tag) {
    switch (tag) {
    case GuidOut: return sig.take({0x10, 0x11}) && sig.runtime("Guid");
    case Timestamp: return sig.take({0x11}) && sig.runtime("DateTimeOffset");
    case CountOut: return sig.take({0x10, 8});
    case Id: return sig.take({0x11}) && sig.runtime("Guid");
    case Provider: return sig.take({0x12}) && sig.runtime("IFormatProvider");
    case Array: return sig.take({0x1d, 5});
    case ByteView: case CharView: case ByteTarget: case CharTarget:
        return sig.take({0x15, 0x11}) &&
               sig.runtime(tag == CharView || tag == ByteView ? "ReadOnlySpan`1" : "Span`1") &&
               sig.take({1, static_cast<uint8_t>(tag == CharView || tag == CharTarget ? 3 : 5)});
    default: return sig.take({static_cast<uint8_t>(tag)});
    }
}

bool method(uint32_t token, std::string_view name, Shape shape, bool constrained, Call& result) {
    for (const auto& row : methods) {
        if (row.name != name) continue;
        if (constrained && !(row.op == Op::Format && row.args[0] == End)) continue;
        auto sig = shape;
        uint8_t count = 0;
        while (count < 11 && row.args[count] != End) ++count;
        if (!sig.take({static_cast<uint8_t>(row.instance ? 0x20 : 0), count}) || !match(sig, row.result)) continue;
        uint8_t i = 0;
        while (i < count && match(sig, row.args[i])) ++i;
        if (i != count || !sig.end()) continue;
        result = {{stack_type(row.result), {}, row.instance}, row.instance ? Type{Kind::GuidValue} : Type{},
                  token, Builtin::GuidValue, static_cast<uint32_t>(row.op)};
        for (i = 0; i < count; ++i) result.signature.parameters.push_back(stack_type(row.args[i]));
        return true;
    }
    return false;
}

Guid from_bytes(const Guid::Bytes& raw, bool big_endian) {
    Guid value;
    if (Guid::from_bytes(raw.data(), raw.size(), big_endian, value) != Status::Success)
        throw StorageError{3, "invalid Guid payload"};
    return value;
}

Guid generate(bool version7, int64_t ms = 0) {
    Guid::Bytes raw{};
#if defined(__EMSCRIPTEN__)
    if (!novaclr_guid_random(raw.data())) throw StorageError{5, "Guid entropy unavailable"};
#elif defined(_WIN32)
    for (size_t i = 0; i < raw.size(); i += sizeof(unsigned int)) {
        unsigned int value = 0;
        if (rand_s(&value)) throw StorageError{5, "Guid entropy unavailable"};
        std::memcpy(raw.data() + i, &value, sizeof(value));
    }
#elif defined(__unix__) || defined(__APPLE__)
    if (getentropy(raw.data(), raw.size())) throw StorageError{5, "Guid entropy unavailable"};
#else
    throw StorageError{5, "Guid entropy unavailable"};
#endif
    if (version7) {
        for (size_t i = 0; i < 6; ++i) raw[5 - i] = static_cast<uint8_t>(ms >> (8 * i));
    }
    raw[6] = static_cast<uint8_t>((raw[6] & 15) | (version7 ? 0x70 : 0x40));
    raw[8] = static_cast<uint8_t>((raw[8] & 63) | 0x80);
    return from_bytes(raw, true);
}

}  // namespace

std::u16string new_guid_text() {
    char16_t buffer[36]{};
    size_t written = 0;
    if (generate(false).try_format(u"D", buffer, std::size(buffer), written) != Status::Success)
        throw StorageError{3, "invalid Guid format"};
    return {buffer, written};
}

bool bind_guid_value(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity) return false;
    if (request.runtime_owner("Guid")) return method(request.token, request.name, request.shape, false, result);
    const bool parse = request.name == "ToGuid";
    if ((!parse && request.name != "ToString") || (request.parent & 7u) != 1 ||
        !assembly_type_ref(request.module, request.parent >> 3, "XmlConvert", "System.Xml",
                           exception_catalog::Scope::XmlReaderWriter)) return false;
    auto sig = request.shape;
    const auto from = parse ? String : Id, to = parse ? Id : String;
    if (!sig.take({0, 1}) || !match(sig, to) || !match(sig, from) || !sig.end()) return false;
    result = {{stack_type(to), {stack_type(from)}, false}, {}, request.token, Builtin::GuidValue,
              static_cast<uint32_t>(parse ? Op::XmlParse : Op::Format)};
    return true;
}

bool bind_constrained_guid(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    const auto& tables = module.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > tables.count(10) || constraint >> 24 != 1 ||
        !runtime_type(module, constraint & 0xffffffu, "Guid")) return false;
    const auto parent = tables.get(10, row, 0);
    return (parent & 7) == 1 && runtime_type(module, parent >> 3, "Object") &&
           method(token, tables.string(tables.get(10, row, 1)), Shape(module, tables.blob(tables.get(10, row, 2))),
                  true, result);
}

bool bind_guid_field(const Module& module, uint32_t token, Call& result) {
    const auto& tables = module.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > tables.count(10)) return false;
    const auto parent = tables.get(10, row, 0);
    if ((parent & 7) != 1) return false;
    Shape sig(module, tables.blob(tables.get(10, row, 2)));
    if (!sig.take({6}) || !match(sig, Id) || !sig.end()) return false;
    const auto name = tables.string(tables.get(10, row, 1));
    uint32_t id = 0;
    if (name != "Empty" || !runtime_type(module, parent >> 3, "Guid")) {
        constexpr auto identity = "System.Diagnostics.StackTrace, Version=10.0.0.0, Culture=neutral, "
                                  "PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
        for (const auto& symbol : symbol_guids) {
            if (symbol.name == name && assembly_type_ref(module, parent >> 3, symbol.owner,
                                                        "System.Diagnostics.SymbolStore", identity)) {
                id = static_cast<uint32_t>(&symbol - symbol_guids) + 1;
                break;
            }
        }
        if (!id) return false;
    }
    result = {{{Kind::GuidValue}, {}, false}, {}, token, Builtin::GuidField, id};
    return true;
}

uint32_t GuidValues::field(uint32_t id) {
    if (!id) return 0;
    Guid value;
    if (id > std::size(symbol_guids) || Guid::parse(symbol_guids[id - 1].value, value) != Status::Success)
        throw StorageError{3, "invalid symbol identifier"};
    return add(value);
}

bool guid_constructor(const Call& call) {
    return call.builtin == Builtin::GuidValue && call.id == static_cast<uint32_t>(Op::Ctor);
}

uint32_t GuidValues::add(Guid value) {
    if (value == Guid{}) return 0;
    if (values_.size() >= 1048576) throw StorageError{7, "Guid value limit"};
    values_.push_back(value);
    return static_cast<uint32_t>(values_.size() - 1);
}

uint32_t GuidValues::restore(const Guid::Bytes& bytes) {
    return add(from_bytes(bytes, true));
}

const GuidValues::Guid& GuidValues::get(uint32_t id) const {
    return values_.at(id);
}

// All non-whitespace Guid syntax is ASCII. Invalid UTF-8 sequences and
// scalars outside the BMP cannot form a digit, delimiter, or whitespace.
static std::u16string guid_text(const std::vector<uint8_t>& data) {
    std::u16string text;
    text.reserve(data.size());
    for (size_t i = 0; i < data.size();) {
        uint32_t c = data[i++];
        if (c >= 0x80) {
            if (c < 0xc2 || c >= 0xf0) return {};
            const size_t n = c < 0xe0 ? 1 : 2;
            c &= n == 1 ? 31 : 15;
            if (data.size() - i < n) return {};
            for (size_t j = 0; j < n; ++j) {
                const auto next = data[i++];
                if ((next & 0xc0) != 0x80) return {};
                c = c * 64 + (next & 63);
            }
            if (n == 2 && c < 0x800) return {};
        }
        text.push_back(static_cast<char16_t>(c));
    }
    return text;
}

GuidResult GuidValues::invoke(const Call& call, uint32_t receiver, const std::vector<Number>& args,
                              const GuidInput& input, StringPool& strings) {
    const auto op = static_cast<Op>(call.id);
    const auto& types = call.signature.parameters;
    const auto arg = [&](size_t i) { return static_cast<uint32_t>(args.at(i).bits); };
    GuidResult result;
    const auto finish = [&](uint32_t bits) {
        result.value = {Kind::I32, bits};
        return result;
    };
    const auto wrap = [&](Guid value) {
        result.value = {Kind::GuidValue, add(value)};
        return result;
    };
    if (op == Op::New) return wrap(generate(false));
    if (op == Op::Version7) {
        using namespace std::chrono;
        // DateTimeOffset inputs have already been resolved to UTC ticks.
        // Truncate before subtracting the epoch so that its preceding tick
        // remains negative even when it lies in the preceding millisecond.
        constexpr int64_t epoch_ms = 62135596800000;
        const auto ms = args.empty() ? duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count()
                                     : static_cast<int64_t>(args[0].bits / 10000) - epoch_ms;
        if (ms < 0) throw GuidError{"System.ArgumentOutOfRangeException", u"timestamp"};
        return wrap(generate(true, ms));
    }
    // XmlConvert.ToGuid follows Guid(string), including overflow in the X format.
    const bool constructor_parse = op == Op::Ctor || op == Op::XmlParse;
    if (constructor_parse || op == Op::Parse || op == Op::ParseExact || op == Op::TryParse || op == Op::TryParseExact) {
        const bool exact = op == Op::ParseExact || op == Op::TryParseExact;
        const bool attempt = op == Op::TryParse || op == Op::TryParseExact;
        Guid::Text source = input.source;
        Guid::Text spec = input.format;
        std::u16string decoded;
        if (types.front().kind == Kind::String) {
            if (arg(0)) source = strings.text(arg(0));
            else source.reset();
            if (exact) {
                if (arg(1)) spec = strings.text(arg(1));
                else spec.reset();
            }
        } else if (types.front().kind == Kind::ReadOnlyByteSpan) {
            decoded = guid_text(input.bytes);
            source = decoded;
        }
        Guid value;
        bool overflow = false;
        const auto status = constructor_parse ? Guid::parse_constructor(source, value, overflow) :
                            exact ? Guid::parse_exact(source, spec, value) : Guid::parse(source, value);
        if (overflow) throw GuidError{"System.OverflowException"};
        if (attempt) {
            if (status == Status::Success) result.parsed = add(value);
            return finish(status == Status::Success);
        }
        if (status == Status::ArgumentNull)
            throw GuidError{"System.ArgumentNullException", constructor_parse ? u"g" : source ? u"format" : u"input"};
        if (status != Status::Success) throw GuidError{"System.FormatException"};
        return wrap(value);
    }
    const auto& self = get(call.signature.instance ? receiver : arg(0));
    switch (op) {
    case Op::Format: case Op::TryFormat: {
        View spec = input.format;
        if (op == Op::Format && call.signature.instance && !args.empty() && arg(0)) spec = strings.text(arg(0));
        char16_t buffer[68]{};
        size_t written = 0;
        const auto status = self.try_format(spec, buffer, op == Op::Format ? 68 : input.capacity, written);
        if (status == Status::Format) throw GuidError{"System.FormatException"};
        if (op == Op::Format) {
            result.value = {Kind::String, strings.create({buffer, written})};
            return result;
        }
        if (status != Status::Success) return finish(0);
        if (types[0].kind == Kind::CharSpan) result.characters.assign(buffer, written);
        else for (size_t i = 0; i < written; ++i) result.bytes.push_back(static_cast<uint8_t>(buffer[i]));
        return finish(1);
    }
    default: throw StorageError{3, "invalid Guid operation"};
    }
}

}  // namespace novaclr::vm::typed
