#include "vm/typed/linked_manifest.h"
#include "vm/typed/linked_format.h"
#include "vm/typed/linked_string_slice.h"

#include "metadata/user_string.h"
#include "vm/typed/static_interface_target.h"
#include "vm/typed/char_span.h"
#include "vm/typed/linked_byte_move.h"
#include "vm/typed/linked_signature.h"
#include "vm/typed/linked_string_construction.h"
#include "vm/typed/linked_type_query.h"
#include "vm/typed/strings.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <map>
#include <utility>

namespace novaclr::vm::typed {

namespace manifest_il {

constexpr uint32_t mask = 0xffffffu;
constexpr size_t max_stack = 8;
constexpr size_t max_locals = 7;
constexpr size_t max_args = 6;

static void require(bool ok, const char* reason) {
    if (!ok) throw metadata::ParseError{5, 0, reason};
}

enum class Slot : uint8_t {
    Void, Assembly, Type, Text, Stream, Char, CharRef, Int, Span, SpanRef, Self, Exception,
    IntRef, BoxInt, WideSize, RangeError,
    ReadRef, Writable, WriteRef, Native, ByteRef, StringType, RuntimeHandle,
    RuntimeHandleRef, TypeAddress, TypeHandle, TypeHandleRef,
    AssemblyRef, QAssembly, Pointer, PinnedText, OutSize, SizePointer, NamePointer, Data, DataEnd, Wide, StreamSelf
};
using K = Slot;
using Shape = std::vector<K>;
using Bytes = std::vector<uint8_t>;
enum class Id : uint8_t {
    Entry, AsSpan, SpanOne, SpanTwo, Length, RawData, Guard, Throw,
    Join, JoinSpans, EmptyTest, CopyString, ReadLength, WriteCtor, WriteLength, CopyTo, Slice,
    Allocate, TypeHandleOf, FromHandle, GetHandle, RuntimeCtor, ToPointer, HandleValue,
    TypeCtor, AsMethodTable, BufferMove, Open, AssemblyCtor, NativeAssembly, GetResource, MarshalName, PinName,
    StreamCtor, UnmanagedCtor, BaseStream, MarshalByRef, ObjectCtor, Initialize, NullPointer, Negative, Sign,
    Substring, SubstringRange, Remove, RemoveRange, InternalSubstring, ThrowSubstring,
    PadLeft, PadLeftChar, PadRight, PadRightChar, WriteFill, SpanFill,
    NegativeInt, GreaterInt, SignInt, CompareInt, ThrowNegativeInt, ThrowGreaterInt,
    StartError, StartTooLarge, IndexLength, NegativeError, GreaterError,
    ByteMove, Name, VirtualName, VirtualOpen, AsPointer, Lookup, SignSlot, ThrowNegative,
    LengthError, WrapError, AccessError, AlreadyOpen, RangeCtor, InvalidCtor,
    NullCtor, AsRef, VirtualHandle, NewText, AddNative, AddInt, Contains, AsByte,
    ShortDestination, Bounds, TooLong, Barrier, CompareSlot, Resource, FormatTwo, FormatThree,
    ActualRangeCtor, VectorAccelerated, Count
};
enum class Field : uint8_t {
    None, Delimiter, Empty, Length, First, SpanReference, SpanLength, WriteReference, WriteLength,
    RuntimeType, TypeAddress, RuntimeAddress, Zero, QPointer, QAssembly, NativeAssembly,
    Data, Offset, Size, Capacity, Access, IsOpen, Owner
};

struct Contract {
    const char* owner;
    const char* name;
    uint16_t flags;
    uint16_t impl;
    Bytes signature;
    K result;
    Shape parameters;
    Bytes locals{};
    Shape types{};
};

struct Step {
    Id target = Id::Count;
    Field field = Field::None;
    std::u16string literal;
};

struct Body {
    Function function;
    Contract contract{};
    std::vector<Step> steps;
};

constexpr auto assembly = "System.Reflection.Assembly";
constexpr auto runtime = "System.Reflection.RuntimeAssembly";
constexpr auto text = "System.String";
constexpr auto type = "System.Type";
constexpr auto span = "System.ReadOnlySpan`1";
constexpr auto writable = "System.Span`1";
constexpr auto runtime_handle = "System.RuntimeTypeHandle";
constexpr auto runtime_class = "System.RuntimeType";
constexpr auto type_handle = "System.Runtime.CompilerServices.TypeHandle";
constexpr auto method_table = "System.Runtime.CompilerServices.MethodTable";
constexpr auto unsafe_type = "System.Runtime.CompilerServices.Unsafe";
constexpr auto null_error = "System.ArgumentNullException";

struct Context {
    StringPool& strings;
    Chars& chars;
    uint64_t& budget;
    const LinkedManifest::Invoke& invoke;
    const LinkedManifest::Trace& trace;
    uint32_t available;
    LinkedStringConstruction pending{};
    LinkedManifest::Region region{};
    uint32_t fields = 0;
    uint32_t requester = 0;
    const LinkedStringSlice::Resource* resource = nullptr;
};

struct Cell {
    K kind = K::Void;
    uint32_t id = 0;
    uint32_t count = 0;
    uint32_t offset = 0;
    bool pending = false;
};

using Args = std::array<Cell, max_args>;

struct Stack {
    std::array<Cell, max_stack> cells{};
    size_t size = 0;
    uint32_t initialized = 0;
    uint32_t assigned = 0;

    Cell pop(K expected) {
        require(size && cells[size - 1].kind == expected, "invalid manifest operand");
        return cells[--size];
    }

    void push(Cell value, size_t limit) {
        require(size < limit && value.kind != K::Void, "manifest evaluation stack limit");
        cells[size++] = value;
    }
};

class Binding final {
public:
    explicit Binding(const Module& source) : core(source), tables(core.tables) {
        require(linked_core_module(core), "manifest requires System.Private.CoreLib");
        for (const auto& entry : core.classes) {
            if (entry.second.enclosing) {
                const auto row = entry.first & mask;
                const auto parent = entry.second.enclosing & mask;
                if (tables.string(tables.get(2, row, 1)) == "ManifestResourceStream" &&
                    tables.string(tables.get(2, parent, 1)) == "RuntimeAssembly" &&
                    tables.string(tables.get(2, parent, 2)) == "System.Reflection")
                    require(names.emplace("System.Reflection.RuntimeAssembly+ManifestResourceStream", entry.first).second,
                            "ambiguous manifest resource stream");
                continue;
            }
            const auto row = entry.first & mask;
            const auto ns = tables.string(tables.get(2, row, 2));
            const auto name = tables.string(tables.get(2, row, 1));
            if (ns != "System" && ns != "System.IO" && ns != "System.Reflection" &&
                ns != "System.Runtime.CompilerServices" && ns != "System.Runtime.InteropServices.Marshalling" &&
                ns != "System.Runtime.InteropServices" && ns != "System.Numerics") continue;
            auto result = names.emplace(std::string(ns) + "." + std::string(name), entry.first);
            if (!result.second) result.first->second = 0;
        }
    }

    uint32_t owner(const char* name) const {
        const auto it = names.find(name);
        require(it != names.end() && it->second, "missing or ambiguous manifest class");
        return it->second;
    }

    void append(Bytes& bytes, const char* name) const {
        const auto coded = (owner(name) & mask) << 2;
        if (coded < 0x80) {
            bytes.push_back(static_cast<uint8_t>(coded));
        } else if (coded < 0x4000) {
            bytes.push_back(static_cast<uint8_t>(0x80 | (coded >> 8)));
            bytes.push_back(static_cast<uint8_t>(coded));
        } else {
            bytes.push_back(static_cast<uint8_t>(0xc0 | (coded >> 24)));
            bytes.push_back(static_cast<uint8_t>(coded >> 16));
            bytes.push_back(static_cast<uint8_t>(coded >> 8));
            bytes.push_back(static_cast<uint8_t>(coded));
        }
    }

    Bytes manifest_signature(bool namespaced) const {
        Bytes sig{0x20, static_cast<uint8_t>(namespaced ? 2 : 1), 0x12};
        append(sig, "System.IO.Stream");
        if (namespaced) {
            sig.push_back(0x12);
            append(sig, type);
        }
        sig.push_back(14);
        return sig;
    }

    Bytes typed(Bytes sig, const char* name, const Bytes& suffix = {}) const {
        append(sig, name);
        sig.insert(sig.end(), suffix.begin(), suffix.end());
        return sig;
    }

    Bytes span_signature(Bytes sig, unsigned count, uint8_t element = 3, const char* name = span) const {
        for (unsigned i = 0; i < count; ++i) {
            sig.insert(sig.end(), {0x15, 0x11});
            append(sig, name);
            sig.insert(sig.end(), {1, element});
            if (element == 0x13) sig.push_back(0);
        }
        return sig;
    }

    bool matches(uint32_t table, uint32_t row, uint32_t column, const Bytes& bytes) const {
        const auto range = tables.blob(tables.get(table, row, column));
        return range.size == bytes.size() &&
            std::equal(bytes.begin(), bytes.end(), core.image.bytes.data() + range.offset);
    }

    const Method& method(const Contract& c) const {
        const auto token = owner(c.owner);
        const Method* selected = nullptr;
        for (const auto& m : core.image.methods) {
            if (m.type != c.owner || m.name != c.name || !matches(6, m.token & mask, 4, c.signature)) continue;
            const auto row = m.token & mask;
            const auto sig = tables.blob(tables.get(6, row, 4));
            require(!selected && m.token >> 24 == 6 && core.owners.at(m.token) == token &&
                    m.flags == c.flags && m.impl_flags == c.impl && tables.get(6, row, 2) == c.flags &&
                    tables.get(6, row, 1) == c.impl && tables.get(6, row, 0) == m.rva &&
                    tables.string(tables.get(6, row, 3)) == c.name &&
                    sig.offset == m.signature_offset && sig.size == m.signature_size,
                    "invalid or duplicate manifest MethodDef");
            selected = &m;
        }
        require(selected != nullptr, "manifest MethodDef not found");
        return *selected;
    }

    void body(Body& target, size_t max_il = 256) const {
        const auto& c = target.contract;
        auto& fn = target.function;
        const auto& m = *fn.method;
        const auto header = core.pe.method_body(m.rva, tables.offset(6, m.token & mask, 0),
                                                {tables.count(1), tables.count(2), tables.count(27)});
        require(m.rva && m.il_size && m.il_size <= max_il && !m.has_sections && !header.has_sections &&
                header.il.offset == m.il_offset && header.il.size == m.il_size &&
                header.local_signature == m.local_signature && header.max_stack == m.max_stack &&
                m.max_stack <= max_stack && m.local_count == c.types.size() &&
                c.types.size() <= max_locals && c.parameters.size() <= max_args &&
                m.parameter_count + ((m.flags & 0x10u) ? 0u : 1u) == c.parameters.size(),
                "invalid manifest frame header");
        if (m.local_signature) {
            require(header.init_locals == m.init_locals && m.local_signature >> 24 == 17 &&
                    matches(17, m.local_signature & mask, 0, c.locals), "invalid manifest locals");
        } else require(c.locals.empty(), "missing manifest locals");
        decode(core, fn);
        require(!fn.code.empty(), "empty manifest body");
        for (const auto& ins : fn.code)
            require((!ins.constraint || (((m.name == "ThrowIfNegative" && ins.op == 0x28) ||
                    (m.name == "ThrowIfGreaterThan" && ins.op == 0x6f)) && ins.constraint >> 24 == 27 &&
                    matches(27, ins.constraint & mask, 0, {0x1e,0}))) &&
                    !ins.tail && !ins.read_only && !ins.is_volatile && !ins.alignment,
                    "unsupported manifest instruction prefix");
    }

    uint32_t field(const char* declaring, const char* name, uint32_t flags, const Bytes& sig) const {
        const auto token = owner(declaring);
        const auto row = token & mask;
        const auto first = tables.get(2, row, 4);
        const auto end = row == tables.count(2) ? tables.count(4) + 1 : tables.get(2, row + 1, 4);
        uint32_t result = 0;
        for (auto i = first; i < end; ++i) {
            if (tables.string(tables.get(4, i, 1)) != name) continue;
            require(!result && tables.get(4, i, 0) == flags && matches(4, i, 2, sig),
                    "invalid manifest field declaration");
            result = 0x04000000u | i;
        }
        require(result != 0, "missing manifest field declaration");
        return result;
    }

    void pair_layout(const char* declaring, uint32_t first, uint32_t second) const {
        const auto row = owner(declaring) & mask;
        const auto start = tables.get(2, row, 4);
        const auto end = row == tables.count(2) ? tables.count(4) + 1 : tables.get(2, row + 1, 4);
        unsigned seen = 0;
        for (auto i = start; i < end; ++i) {
            if (tables.get(4, i, 0) & 0x10) continue;
            require(seen < 2 && (0x04000000u | i) == (seen == 0 ? first : second),
                    "unexpected manifest storage layout");
            ++seen;
        }
        require(seen == 2, "incomplete manifest storage layout");
    }

    // Project a readonly primitive initialized directly at entry. Nothing
    // else in Type's initializer is exposed or counted as a managed call.
    uint32_t primitive(uint32_t field_token) const {
        Body init;
        init.contract = {type, ".cctor", 0x1891, 0, {0, 0, 1}, K::Void, {}};
        auto& fn = init.function;
        fn.method = &method(init.contract);
        fn.owner = owner(type);
        fn.origin = &core.image;
        body(init);
        const auto& code = fn.code;
        require(code.size() >= 3 && code[0].op >= 0x15 && code[0].op <= 0x20 && code[0].operand <= 0xffff &&
                code[1].op == 0x80 && code[1].operand == field_token && code.back().op == 0x2a,
                "unsupported primitive field initialization");
        for (size_t i = 2; i + 1 < code.size(); ++i) {
            const auto& ins = code[i];
            require(ins.op == 0x14 || ins.op == 0xfe06 || ins.op == 0x73 || ins.op == 0x28 ||
                    ins.op == 0x7e || (ins.op == 0x80 && ins.operand != field_token),
                    "unsupported primitive initializer suffix");
        }
        return code[0].operand;
    }

    void span_owner(uint32_t member, uint8_t element, const char* name = span) const {
        require(member >> 24 == 10, "expected closed span MemberRef");
        const auto coded = tables.get(10, member & mask, 0);
        require((coded & 7u) == 4 && matches(27, coded >> 3, 0, span_signature({}, 1, element, name)),
                "wrong manifest span owner");
    }

    const Module& core;
    const metadata::Tables& tables;
    std::map<std::string, uint32_t> names;
};

class Program {
public:
    explicit Program(const Module& core, uint32_t declaration) {
        const Binding bind(core);
        const auto& t = bind.tables;
        const auto concrete = bind.owner(runtime);
        const auto base = bind.owner(assembly);
        const auto runtime_type = bind.owner("System.RuntimeType");
        const auto info = bind.owner("System.Reflection.TypeInfo");
        require(core.classes.at(concrete).sealed && core.classes.at(base).abstract &&
                t.get(2, concrete & mask, 3) == ((base & mask) << 2) &&
                core.classes.at(runtime_type).sealed &&
                t.get(2, runtime_type & mask, 3) == ((info & mask) << 2) &&
                t.get(2, info & mask, 3) == ((bind.owner(type) & mask) << 2) &&
                t.get(2, bind.owner(span) & mask, 0) == 0x100109 &&
                t.get(2, bind.owner(span) & mask, 3) == ((bind.owner("System.ValueType") & mask) << 2),
                "invalid manifest receiver hierarchy");
        const auto name = "GetManifestResourceStream";
        const auto entry = bind.manifest_signature(true);
        const auto single = bind.manifest_signature(false);
        const auto typed = bind.method({assembly, name, 0x1c6, 0, entry, K::Stream, {}}).token;
        const auto untyped = bind.method({assembly, name, 0x1c6, 0, single, K::Stream, {}}).token;
        require(declaration == typed || declaration == untyped, "wrong manifest virtual declaration");
        root = declaration == typed ? Id::Entry : Id::Open;
        const auto add = [&](Id id, Contract c) { define(bind, id, std::move(c)); };
        add(Id::Entry, {runtime, name, 0xc6, 0, entry, K::Stream, {K::Assembly, K::Type, K::Text},
                        {7, 3, 14, 3, 14}, {K::Text, K::Char, K::Text}});
        auto as_span = bind.span_signature({0, 1}, 1);
        as_span.push_back(14);
        add(Id::AsSpan, {"System.MemoryExtensions", "AsSpan", 0x96, 0x100, as_span, K::Span, {K::Text},
                         bind.span_signature({7, 1}, 1), {K::Span}});
        add(Id::SpanOne, {span, ".ctor", 0x1886, 0x100, {0x20, 1, 1, 0x10, 0x13, 0},
                          K::Void, {K::Self, K::CharRef}});
        add(Id::SpanTwo, {span, ".ctor", 0x1883, 0x100, {0x20, 2, 1, 0x10, 0x13, 0, 8},
                          K::Void, {K::Self, K::CharRef, K::Int}});
        add(Id::Length, {text, "get_Length", 0x886, 0, {0x20, 0, 8}, K::Int, {K::Text}});
        add(Id::RawData, {text, "GetRawStringData", 0x83, 0, {0x20, 0, 0x10, 3}, K::CharRef, {K::Text}});
        add(Id::Guard, {null_error, "ThrowIfNull", 0x96, 0, {0, 2, 1, 28, 14}, K::Void, {K::Type, K::Text}});
        add(Id::Throw, {null_error, "Throw", 0x93, 0, {0, 1, 1, 14}, K::Void, {K::Text}});
        add(Id::VirtualName, {type, "get_Namespace", 0xdc6, 0, {0x20, 0, 14}, K::Text, {K::Type}});
        add(Id::Name, {runtime_class, "get_Namespace", 0x8c6, 0, {0x20,0,14}, K::Text, {K::Type}});
        if (root == Id::Entry) {
            query = std::make_unique<LinkedTypeQuery>(core, at(Id::VirtualName).function.method->token,
                                                      LinkedTypeQuery::Entry::Namespace);
            require(&query->target() == at(Id::Name).function.method, "wrong namespace virtual override");
            bytes += query->bytes();
        }
        add(Id::NullCtor, {null_error, ".ctor", 0x1886, 0, {0x20, 1, 1, 14}, K::Exception, {K::Text}});
        add(Id::AsRef, {"System.Runtime.CompilerServices.Unsafe", "AsRef", 0x96, 0x100,
                        {0x10, 1, 1, 0x10, 0x1e, 0, 0x10, 0x1e, 0}, K::CharRef, {K::CharRef}});
#include "vm/typed/linked_manifest_strings.inc"
#include "vm/typed/linked_manifest_stream.inc"
        const auto delimiter = bind.field(type, "Delimiter", 0x36, {6, 3});
        primitive = bind.primitive(delimiter);
        bind.pair_layout(span, bind.field(span, "_reference", 0x23, {6, 0x10, 0x13, 0}),
                         bind.field(span, "_length", 0x21, {6, 8}));
        validate(bind, delimiter, zero, stream_fields);
    }

    explicit Program(const Module& core);

private:
    void define(const Binding& bind, Id id, Contract c) {
        auto& node = nodes[static_cast<size_t>(id)];
        node.function.method = &bind.method(c);
        node.function.origin = &bind.core.image;
        node.function.owner = bind.owner(c.owner);
        node.contract = std::move(c);
        if (id < Id::ByteMove) {
            bind.body(node, id == Id::SpanFill ? 1024u : 256u);
            bytes += node.function.method->il_size;
        }
    }

    void validate(const Binding& bind, uint32_t delimiter, uint32_t zero,
                  const std::map<uint32_t, Field>& stream_fields) {
        const auto& t = bind.tables;
        const auto length = bind.field(text, "_stringLength", 0xa1, {6, 8});
        const auto first = bind.field(text, "_firstChar", 0x81, {6, 3});
        bind.pair_layout(text, length, first);
        const auto empty = bind.field(text, "Empty", 0x36, {6, 14});
        const auto handle_type = bind.field(runtime_handle, "m_type", 3, bind.typed({6, 0x12}, runtime_class));
        const auto address = bind.field(type_handle, "m_asTAddr", 0x21, {6, 0xf, 1});
        const auto runtime_address = bind.field(runtime_class, "m_handle", 3, {6, 0x18});
        const metadata::UserStringHeap strings(bind.core.pe);
        for (size_t i = 0; i < static_cast<size_t>(Id::ByteMove); ++i) {
            auto& node = nodes[i];
            if (!node.function.method) continue;
            const auto id = static_cast<Id>(i);
            if (id == Id::SpanFill) {
                const auto& code = node.function.code;
                require(code.size() > 4 && code[0].op == 0x28 && code[1].op == 0x3a &&
                        code[2].op == 0x28 && code[3].op == 0x39 && code[1].target == code[3].target &&
                        code[3].target > 4 && code[3].target < code.size() &&
                        resolve(bind, id, code[0]) == Id::Contains &&
                        resolve(bind, id, code[2]) == Id::VectorAccelerated,
                        "invalid SpanHelpers.Fill capability guards");
            }
            for (const auto& ins : node.function.code) {
                if (id == Id::SpanFill && node.steps.size() >= 4 &&
                    node.steps.size() < node.function.code[3].target) {
                    node.steps.emplace_back();
                    continue;
                }
                const auto token = ins.operand;
                const auto row = token & mask;
                Step step;
                if (ins.op == 0x28 || ins.op == 0x6f || ins.op == 0x73) {
                    step.target = resolve(bind, id, ins);
                } else if (ins.op == 0x72) {
                    step.literal = strings.read(token, node.function.method->il_offset + ins.il + 1, 256);
                    bytes += step.literal.size() * sizeof(char16_t);
                } else if (ins.op == 0x7e) {
                    require(token && (token == delimiter || token == empty || token == zero),
                            "wrong manifest static field");
                    step.field = token == delimiter ? Field::Delimiter : token == zero ? Field::Zero : Field::Empty;
                } else if (ins.op == 0x7c) {
                    require(token == first, "wrong manifest string address");
                    step.field = Field::First;
                } else if (ins.op == 0x7b || ins.op == 0x7d) {
                    if (const auto it = stream_fields.find(token); it != stream_fields.end()) {
                        step.field = it->second;
                        require((ins.op == 0x7b && ((step.field == Field::NativeAssembly && id == Id::NativeAssembly) ||
                            (step.field == Field::IsOpen && id == Id::Initialize))) ||
                            (ins.op == 0x7d && ((step.field == Field::Owner && id == Id::StreamCtor) ||
                            ((step.field == Field::QPointer || step.field == Field::QAssembly) && id == Id::AssemblyCtor) ||
                            (step.field >= Field::Data && step.field <= Field::IsOpen && id == Id::Initialize))),
                            "wrong resource stream field owner");
                    } else if (token == length && ins.op == 0x7b) step.field = Field::Length;
                    else if (token == handle_type) step.field = Field::RuntimeType;
                    else if (token == address) step.field = Field::TypeAddress;
                    else if (token == runtime_address && ins.op == 0x7b) step.field = Field::RuntimeAddress;
                    else {
                        require(token >> 24 == 10, "wrong manifest field reference");
                        const auto coded = t.get(10, row, 0);
                        const bool mut = (coded & 7u) == 4 && bind.matches(27, coded >> 3, 0,
                            bind.span_signature({}, 1, 0x13, writable));
                        if (!mut) bind.span_owner(token, 0x13);
                        const auto member = t.string(t.get(10, row, 1));
                        if (member == "_reference" && bind.matches(10, row, 2, {6, 0x10, 0x13, 0}))
                            step.field = mut ? Field::WriteReference : Field::SpanReference;
                        else if (member == "_length" && bind.matches(10, row, 2, {6, 8}))
                            step.field = mut ? Field::WriteLength : Field::SpanLength;
                        else require(false, "invalid manifest span field");
                    }
                } else if (ins.op == 0x81) {
                    require(id == Id::SpanFill && token >> 24 == 27 &&
                            bind.matches(27, row, 0, {0x1e, 0}), "invalid closed Fill element");
                } else if (ins.op == 0x8c) {
                    require((id == Id::ThrowNegativeInt || id == Id::ThrowGreaterInt) && token >> 24 == 27 &&
                            bind.matches(27, row, 0, {0x1e, 0}), "invalid closed integer box");
                } else if (ins.op == 0xd0 || ins.op == 0xfe1c) {
                    require((ins.op == 0xd0 ? id == Id::TypeHandleOf : id == Id::BufferMove) &&
                            token >> 24 == 27 && bind.matches(27, row, 0, {0x1e, 0}),
                            "invalid closed method type parameter");
                } else if (ins.op == 0xfe15) {
                    require(token >> 24 == 27 && bind.matches(27, row, 0, bind.span_signature({}, 1)),
                            "wrong manifest span initobj");
                }
                node.steps.push_back(std::move(step));
            }
            evaluate(id, {}, nullptr, 0);
        }
    }

public:
    const Body& at(Id id) const { return nodes.at(static_cast<size_t>(id)); }
    size_t bytes = 0;
    Id root = Id::Entry;

    Cell evaluate(Id id, Args args, Context* context, uint32_t depth) const;

private:
    Id resolve_slice(const Binding& bind, Id caller, const Instruction& ins) const;

    Id resolve(const Binding& bind, Id caller, const Instruction& ins) const {
        if (caller >= Id::Substring && caller <= Id::GreaterError) return resolve_slice(bind, caller, ins);
        const auto token = ins.operand;
        const auto row = token & mask;
        const auto& t = bind.tables;
        const auto definition = [&](Id id) { return at(id).function.method->token; };
        Id id = Id::Count;
        if (token >> 24 == 6) {
            for (size_t i = 0; i < nodes.size(); ++i)
                if (nodes[i].function.method && nodes[i].function.method->token == token) id = static_cast<Id>(i);
            if (id == Id::VirtualHandle) id = Id::GetHandle;
            else if (id == Id::VirtualName) id = Id::Name;
            else if (id == Id::VirtualOpen) id = Id::Open;
            else require(id != Id::GetHandle && id != Id::Name && id != Id::Open, "expected virtual declaration");
            require(id != Id::SpanOne && id != Id::SpanTwo && id != Id::ReadLength &&
                    id != Id::WriteLength && id != Id::WriteCtor && id != Id::Slice && id != Id::CopyTo &&
                    id != Id::AsRef && id != Id::AsByte && id != Id::AddInt && id != Id::AddNative &&
                    id != Id::Contains && id != Id::BufferMove && id != Id::TypeHandleOf &&
                    id != Id::AsPointer && id != Id::Negative && id != Id::ThrowNegative && id != Id::Sign,
                    "uninstantiated manifest dependency");
        } else if (token >> 24 == 10 && caller == Id::Negative) {
            const auto parent = t.get(10,row,0);
            require(ins.op == 0x28 && ins.constraint && (parent & 7u) == 4 &&
                    bind.matches(27, parent >> 3, 0, bind.typed({0x15,0x12},"System.Numerics.INumberBase`1",{1,0x1e,0})) &&
                    t.string(t.get(10,row,1)) == "IsNegative" &&
                    bind.matches(10,row,2,at(Id::SignSlot).contract.signature), "invalid Int64 sign constraint");
            id = Id::Sign;
        } else if (token >> 24 == 10) {
            const auto element = static_cast<uint8_t>(caller == Id::Slice || caller == Id::CopyTo ? 0x13 : 3);
            const auto member = t.string(t.get(10, row, 1));
            for (const auto candidate : {Id::SpanOne, Id::SpanTwo, Id::WriteCtor, Id::ReadLength,
                                         Id::WriteLength, Id::CopyTo, Id::Slice}) {
                const auto& c = at(candidate).contract;
                if (member != c.name || !bind.matches(10, row, 2, c.signature)) continue;
                const auto coded = t.get(10, row, 0);
                if ((coded & 7u) != 4 || !bind.matches(27, coded >> 3, 0,
                        bind.span_signature({}, 1, element, c.owner))) continue;
                require(id == Id::Count, "ambiguous span dependency");
                id = candidate;
            }
        } else if (token >> 24 == 43) {
            const auto spec = [&](Id target, const Bytes& sig) {
                if (at(target).function.method && t.get(43, row, 0) == ((definition(target) & mask) << 1) &&
                    bind.matches(43, row, 1, sig))
                    id = target;
            };
            if (!slice_source) spec(Id::AsPointer, bind.typed({10,1,0x12},runtime));
            spec(Id::Negative, {10,1,10});
            spec(Id::ThrowNegative, {10,1,0x1e,0});
            spec(Id::AsRef, {10, 1, 0x13, 0});
            spec(Id::TypeHandleOf, {10, 1, 14});
            spec(Id::AddNative, {10, 1, 0x13, 0});
            spec(Id::AddInt, {10, 1, 3});
            spec(Id::BufferMove, caller == Id::CopyTo ? Bytes{10, 1, 0x13, 0} : Bytes{10, 1, 3});
            spec(Id::Contains, {10, 1, 0x1e, 0});
            spec(Id::AsByte, {10, 2, 0x1e, 0, 5});
        }
        const bool permitted =
            (caller == Id::Entry && (id == Id::Guard || id == Id::Name || id == Id::Join ||
                                     id == Id::JoinSpans || id == Id::AsSpan || id == Id::SpanOne || id == Id::Open)) ||
            (caller == Id::AsSpan && (id == Id::RawData || id == Id::Length || id == Id::SpanTwo)) ||
            (caller == Id::SpanOne && id == Id::AsRef) ||
            (caller == Id::Guard && id == Id::Throw) ||
            (caller == Id::Throw && id == Id::NullCtor) ||
            (caller == Id::Join && (id == Id::EmptyTest || id == Id::Length || id == Id::Allocate ||
                                    id == Id::TooLong || id == Id::CopyString)) ||
            (caller == Id::EmptyTest && id == Id::Length) ||
            (caller == Id::CopyString && (id == Id::Length || id == Id::AddInt || id == Id::BufferMove)) ||
            (caller == Id::JoinSpans && (id == Id::ReadLength || id == Id::Allocate || id == Id::Length ||
                                         id == Id::WriteCtor || id == Id::CopyTo || id == Id::Slice)) ||
            (caller == Id::CopyTo && (id == Id::WriteLength || id == Id::BufferMove ||
                                      id == Id::ShortDestination)) ||
            (caller == Id::Slice && (id == Id::Bounds || id == Id::AddNative || id == Id::WriteCtor)) ||
            (caller == Id::BufferMove && (id == Id::AsByte || id == Id::Contains ||
                                          id == Id::ByteMove || id == Id::Barrier)) ||
            (caller == Id::Allocate && (id == Id::TypeHandleOf || id == Id::AsMethodTable || id == Id::NewText)) ||
            (caller == Id::TypeHandleOf && (id == Id::FromHandle || id == Id::GetHandle ||
                                            id == Id::ToPointer || id == Id::TypeCtor)) ||
            (caller == Id::GetHandle && id == Id::RuntimeCtor) ||
            (caller == Id::ToPointer && id == Id::HandleValue) ||
            (caller == Id::Open && (id == Id::AssemblyCtor || id == Id::GetResource || id == Id::StreamCtor)) ||
            (caller == Id::AssemblyCtor && (id == Id::AsPointer || id == Id::NativeAssembly)) ||
            (caller == Id::GetResource && (id == Id::MarshalName || id == Id::Lookup)) ||
            (caller == Id::MarshalName && id == Id::PinName) ||
            (caller == Id::StreamCtor && id == Id::UnmanagedCtor) ||
            (caller == Id::UnmanagedCtor && (id == Id::BaseStream || id == Id::Initialize)) ||
            (caller == Id::BaseStream && id == Id::MarshalByRef) ||
            (caller == Id::MarshalByRef && id == Id::ObjectCtor) ||
            (caller == Id::Initialize && (id == Id::NullPointer || id == Id::Negative ||
                                         (id >= Id::LengthError && id <= Id::InvalidCtor))) ||
            (caller == Id::NullPointer && id == Id::Throw) ||
            (caller == Id::Negative && (id == Id::Sign || id == Id::ThrowNegative));
        const bool construct = created(id) != K::Void || id == Id::NullCtor ||
                               id == Id::RangeCtor || id == Id::InvalidCtor;
        const bool instance = id == Id::Length || id == Id::RawData || id == Id::Name ||
                              id == Id::Open || id == Id::GetHandle || id == Id::PinName;
        require(permitted && ins.op == (construct ? 0x73u : instance ? 0x6fu : 0x28u),
                "unsupported manifest call edge");
        return id;
    }

    static K created(Id id) {
        switch (id) {
        case Id::SpanOne: case Id::SpanTwo: return K::Span;
        case Id::WriteCtor: return K::Writable;
        case Id::RuntimeCtor: return K::RuntimeHandle;
        case Id::TypeCtor: return K::TypeHandle;
        case Id::AssemblyCtor: return K::QAssembly;
        case Id::StreamCtor: return K::Stream;
        default: return K::Void;
        }
    }

    Cell call(const Method&, const Instruction&, Id, Args, Context&, uint32_t) const;
    std::array<Body, static_cast<size_t>(Id::Count)> nodes;
    uint32_t primitive = 0;
    uint32_t string_type = 0;
    std::unique_ptr<LinkedByteMove> move;
    std::unique_ptr<LinkedTypeQuery> query;
    const Module* slice_source = nullptr;
};

#include "vm/typed/linked_string_slice_bind.inc"

Cell Program::call(const Method& caller, const Instruction& ins, Id target, Args args,
                   Context& context, uint32_t depth) const {
    const auto& node = at(target);
    if (context.trace) context.trace(caller, ins, *node.function.method, nullptr);
    if (target <= Id::Name) {
        const auto& callee = *node.function.method;
        if (depth <= 1 || !context.budget)
            throw ir::Error{7, caller.token, ins.il, "manifest depth or fuel limit", node.function.origin};
        if (context.trace) context.trace(caller, ins, callee, "enter");
        Cell result;
        try {
            if (target == Id::Name) {
                require(query != nullptr, "missing namespace query");
                result = {K::Text, context.invoke.type_namespace(*query, args[0].id, depth - 1)};
            } else if (target == Id::ByteMove) {
                const auto bytes_to_move = args[2].id;
                const auto count = static_cast<uint32_t>(bytes_to_move / sizeof(char16_t));
                require(args[0].pending && !args[1].pending && bytes_to_move % sizeof(char16_t) == 0 &&
                        count <= args[0].count && count <= args[1].count, "invalid string copy owners or bounds");
                const auto src = context.chars.view(args[1].id, args[1].offset, count, context.strings);
                const auto* input = reinterpret_cast<const unsigned char*>(src.empty() ? u"" : src.data());
                auto* output = context.pending.region(args[0].offset, count);
                move->run(input, output, bytes_to_move, context.budget, depth - 1, context.trace);
            } else {
                result = evaluate(target, args, &context, depth - 1);
                if (result.pending && (target == Id::JoinSpans || target == Id::Join))
                    result = {K::Text, context.pending.publish(context.strings)};
            }
        } catch (...) {
            if (context.trace) context.trace(caller, ins, callee, "unwind");
            throw;
        }
        if (context.trace) context.trace(caller, ins, callee, "return");
        return result;
    }
    if (slice_source && context.trace) context.trace(caller, ins, *node.function.method, "service");
    switch (target) {
    case Id::Resource:
        require(slice_source && context.resource, "missing string exception resource service");
        return {K::Text, (*context.resource)(*slice_source, args[0].id)};
    case Id::FormatTwo: case Id::FormatThree: {
        auto& strings = context.strings;
        const auto& format = strings.text(args[0].id);
        const auto& label = strings.text(args[1].id);
        const auto message = target == Id::FormatTwo
            ? linked_format(format, label, 8, args[2].id, nullptr)
            : linked_format(format, 8, args[2].id, 8, args[3].id, nullptr, &label);
        return {K::Text, strings.create(message)};
    }
    case Id::ActualRangeCtor:
        return {K::RangeError, args[0].id, args[2].id, args[1].id};
    case Id::RangeCtor:
        if (slice_source) return {K::RangeError, args[0].id, args[1].id};
        throw ir::Error{5, caller.token, ins.il, "unsupported resource stream guard", node.function.origin};
    case Id::AsPointer: return {K::Pointer, args[0].id};
    case Id::Lookup: {
        require(args[0].id && args[0].id == args[0].count && args[2].id,
                "wrong resource QCall handles");
        const auto active = context.available - depth + 1;
        context.region = context.invoke.lookup(args[0].id, args[1].id, active);
        context.requester = args[0].id;
        return {K::Data,context.region.assembly,context.region.size};
    }
    case Id::ThrowNegative: case Id::LengthError: case Id::WrapError:
    case Id::AccessError: case Id::AlreadyOpen: case Id::InvalidCtor:
        throw ir::Error{5, caller.token, ins.il, "unsupported resource stream guard", node.function.origin};
    case Id::NewText:
        require(args[0].id == string_type, "invalid allocator method table");
        context.pending.allocate(context.strings, args[1].id);
        return {K::Text, 1, 0, 0, true};
    case Id::AddNative: case Id::AddInt: {
        auto value = args[0];
        require(args[1].id <= value.count, "char byref offset out of range");
        value.offset += args[1].id;
        value.count -= args[1].id;
        return value;
    }
    case Id::Contains: return {K::Int, 0}; // Closed Char is a primitive value type.
    case Id::VectorAccelerated: return {K::Int, 0};
    case Id::AsByte:
        args[0].kind = K::ByteRef;
        return args[0];
    case Id::Bounds: case Id::TooLong: case Id::ShortDestination: case Id::Barrier:
        throw ir::Error{5, caller.token, ins.il, "unsupported string copy guard", node.function.origin};
    case Id::NullCtor: return {K::Exception, args[0].id};
    case Id::AsRef: return args[0];
    default: throw ir::Error{3, caller.token, ins.il, "invalid manifest edge", node.function.origin};
    }
}

// The same instructions are checked and run. Only forward branches are
// admitted. An incoming stack is merged at every successor before the next
// instruction is validated. The execution pass follows the actual operands.
Cell Program::evaluate(Id id, Args args, Context* context, uint32_t depth) const {
    const auto& node = at(id);
    const auto& fn = node.function;
    const auto& m = *fn.method;
    const auto& c = node.contract;
    const bool check = context == nullptr;
    for (size_t i = 0; i < c.parameters.size(); ++i) args[i].kind = c.parameters[i];
    std::array<Cell, max_locals> locals{};
    for (size_t i = 0; i < c.types.size(); ++i) locals[i].kind = c.types[i];
    std::vector<Stack> incoming;
    std::vector<bool> live;
    if (check) {
        incoming.resize(fn.code.size());
        live.resize(fn.code.size());
        live[0] = true;
    }
    Cell self{created(id)};
    Stack stack;
    for (size_t pc = 0; pc < fn.code.size();) {
        if (check) {
            if (id == Id::SpanFill && pc >= 4 && pc < fn.code[3].target) {
                require(!live[pc], "reachable SIMD fill instruction");
                ++pc;
                continue;
            }
            require(live[pc], "unreachable manifest instruction");
            stack = incoming[pc];
        }
        const auto& ins = fn.code[pc];
        const auto& step = node.steps[pc];
        const auto op = ins.op;
        const auto arg = ins.operand;
        if (!check) {
            if (!context->budget) throw ir::Error{7, m.token, ins.il, "manifest instruction limit", fn.origin};
            --context->budget;
        }
        const auto merge = [&](size_t next) {
            const bool backedge = id == Id::SpanFill && op == 0x44 && next < pc && next >= fn.code[3].target;
            require((backedge || next > pc) && next < fn.code.size(), "invalid manifest branch");
            require(id != Id::SpanFill || next < 4 || next >= fn.code[3].target, "branch into excluded SIMD fill");
            if (!check) return;
            auto& prior = incoming[next];
            if (!live[next]) {
                require(!backedge, "unreached manifest loop header");
                prior = stack;
                live[next] = true;
                return;
            }
            require(!backedge || (prior.assigned & stack.assigned) == prior.assigned,
                    "manifest loop local assignment mismatch");
            prior.assigned &= stack.assigned;
            require(stack.size == prior.size && stack.initialized == prior.initialized, "invalid manifest join");
            for (size_t i = 0; i < stack.size; ++i) {
                const auto kind = stack.cells[i].kind;
                require(kind == prior.cells[i].kind && (kind != K::SpanRef ||
                        stack.cells[i].id == prior.cells[i].id), "manifest stack type mismatch");
            }
        };
        const auto push = [&](Cell value) { stack.push(value, m.max_stack); };
        size_t next = pc + 1;
        bool fallthrough = true;
        if ((op >= 2 && op <= 5) || op == 0x0e) {
            require(arg < c.parameters.size(), "manifest argument index");
            push(args[arg]);
        } else if (op == 0x0f) {
            require(arg < c.parameters.size(), "manifest argument address");
            auto value = args[arg];
            if (id == Id::GreaterInt && value.kind == K::Int) value.kind = K::IntRef;
            else if (value.kind == K::Span) value.kind = K::ReadRef;
            else if (value.kind == K::Writable) value.kind = K::WriteRef;
            else if (value.kind == K::RuntimeHandle) value.kind = K::RuntimeHandleRef;
            else require(false, "unsupported manifest argument address");
            push(value);
        } else if ((op >= 6 && op <= 9) || op == 0x11) {
            require(arg < c.types.size() && c.types[arg] != K::Void, "manifest local index");
            require(m.init_locals || (stack.assigned & (1u << arg)), "uninitialized manifest local");
            push(locals[arg]);
        } else if ((op >= 10 && op <= 13) || op == 0x13) {
            require(arg < c.types.size() && c.types[arg] != K::Void, "manifest local index");
            locals[arg] = stack.pop(c.types[arg]);
            stack.assigned |= 1u << arg;
        } else if (op == 0x12) {
            require(arg < c.types.size(), "manifest local address");
            auto value = locals[arg];
            if (id == Id::Open && value.kind == K::Assembly) {
                require(stack.assigned & (1u << arg), "uninitialized resource owner");
                push({K::AssemblyRef, value.id});
            } else if (id == Id::Open && value.kind == K::Int) {
                push({K::OutSize, arg + 1});
            } else if (value.kind == K::Writable || value.kind == K::TypeHandle) {
                require(stack.assigned & (1u << arg), "uninitialized manifest local address");
                value.kind = value.kind == K::Writable ? K::WriteRef : K::TypeHandleRef;
                push(value);
            } else if (value.kind == K::Char) {
                require(m.init_locals || (stack.assigned & (1u << arg)), "uninitialized char local");
                // These byrefs flow only into ReadOnlySpan, never back into
                // caller storage. Keep one UTF-16 code unit in the VM arena.
                const auto unit = static_cast<char16_t>(value.id);
                push({K::CharRef, check ? 0u : context->chars.create(std::u16string_view(&unit, 1)), 1});
            } else {
                require(value.kind == K::Span, "invalid manifest local address");
                push({K::SpanRef, arg});
            }
        } else if (op == 0xfe15) {
            const auto local = stack.pop(K::SpanRef);
            require(local.id < c.types.size() && c.types[local.id] == K::Span, "invalid manifest initobj");
            locals[local.id] = {K::Span};
            stack.assigned |= 1u << local.id;
        } else if (op == 0x14) {
            push({id == Id::Open ? K::Stream : K::Text});
        } else if (op >= 0x15 && op <= 0x20) {
            push({K::Int, arg});
        } else if (op == 0x72) {
            const auto literal = check ? 0u : slice_source ? context->strings.symbol(step.literal)
                                                           : context->strings.create(step.literal);
            push({K::Text, literal});
        } else if (op == 0x25 || op == 0x26) {
            require(stack.size != 0, "empty manifest stack");
            const auto copy = stack.cells[stack.size - 1];
            if (op == 0x25) push(copy);
            else --stack.size;
        } else if (op == 0xd0) {
            push({K::RuntimeHandle, string_type});
        } else if (op == 0xfe1c) {
            push({K::Int, sizeof(char16_t)});

#include "vm/typed/linked_string_slice_ops.inc"
#include "vm/typed/linked_manifest_stream_ops.inc"
        } else if (op == 0xd3 || op == 0xe0) {
            const auto value = stack.pop(K::Int).id;
            if (id == Id::HandleValue) {
                require(op == 0xd3 && !value, "invalid type pointer conversion");
                push({K::TypeAddress});
            } else {
                require(check || value <= INT32_MAX, "negative manifest size");
                push({K::Native, value});
            }
        } else if (op == 0x5a) {
            const auto rhs = stack.pop(K::Native).id;
            const auto lhs = stack.pop(K::Native).id;
            require(check || !rhs || lhs <= UINT32_MAX / rhs, "manifest byte count overflow");
            push({K::Native, lhs * rhs});
        } else if (op == 0x58 || op == 0x59 || op == 0xd6 || op == 0xfe01) {
            const auto rhs = stack.pop(K::Int).id;
            const auto lhs = stack.pop(K::Int).id;
            if (op == 0xd6 && !check && (lhs > INT32_MAX || rhs > INT32_MAX - lhs))
                throw ir::Error{6, m.token, ins.il, "System.OverflowException", fn.origin};
            push({K::Int, op == 0xfe01 ? static_cast<uint32_t>(lhs == rhs) : op == 0x59 ? lhs - rhs : lhs + rhs});
        } else if (op == 0x7e) {
            if (step.field == Field::Zero) push({K::Native});
            else if (step.field == Field::Delimiter) push({K::Char, primitive});
            else push({K::Text, check ? 0u : context->strings.create(u"")});
        } else if (op == 0x7b || op == 0x7c) {
            switch (step.field) {
            case Field::NativeAssembly: push({K::Native,stack.pop(K::Assembly).id}); break;
            case Field::IsOpen:
                stack.pop(K::StreamSelf);
                push({K::Int,check ? 0u : (context->fields >> 5) & 1u});
                break;
            case Field::Length: case Field::First: {
                const auto receiver = stack.pop(K::Text);
                if (!check && slice_source && !receiver.id && !receiver.pending)
                    throw ir::Error{6, m.token, ins.il, "System.NullReferenceException", fn.origin};
                const auto size = check ? 0u : receiver.pending ? context->pending.length() :
                                  static_cast<uint32_t>(context->strings.text(receiver.id).size());
                if (id == Id::PinName) push({K::PinnedText,receiver.id,size});
                else if (step.field == Field::Length) push({K::Int, size});
                else {
                    const auto owner = check || receiver.pending ? 0u : context->chars.from_string(receiver.id);
                    push({K::CharRef, owner, size, 0, receiver.pending});
                }
                break;
            }
            case Field::RuntimeType:
                push({K::StringType, stack.pop(K::RuntimeHandleRef).id});
                break;
            case Field::RuntimeAddress:
                push({K::TypeAddress, stack.pop(K::StringType).id});
                break;
            case Field::TypeAddress:
                push({K::TypeAddress, stack.pop(K::TypeHandleRef).id});
                break;
            case Field::SpanLength: case Field::WriteLength:
                push({K::Int, stack.pop(step.field == Field::SpanLength ? K::ReadRef : K::WriteRef).count});
                break;
            case Field::SpanReference: case Field::WriteReference: {
                auto value = stack.pop(step.field == Field::SpanReference ? K::ReadRef : K::WriteRef);
                value.kind = K::CharRef;
                push(value);
                break;
            }
            default: require(false, "invalid manifest field load");
            }
        } else if (op == 0x7d) {
            if (step.field == Field::RuntimeType || step.field == Field::TypeAddress) {
                const bool runtime_ctor = step.field == Field::RuntimeType;
                require(id == (runtime_ctor ? Id::RuntimeCtor : Id::TypeCtor) && !stack.initialized,
                        "invalid type handle initialization");
                self.id = stack.pop(runtime_ctor ? K::StringType : K::TypeAddress).id;
                stack.pop(K::Self);
                stack.initialized = 3;
            } else {
                const auto mut = step.field == Field::WriteReference || step.field == Field::WriteLength;
                const auto reference = step.field == Field::SpanReference || step.field == Field::WriteReference;
                require(self.kind == (mut ? K::Writable : K::Span), "wrong span constructor owner");
                const auto value = stack.pop(reference ? K::CharRef : K::Int);
                stack.pop(K::Self);
                if (reference) {
                    require(stack.initialized == 0 && (check || mut == value.pending),
                            "invalid manifest reference initialization");
                    self = value;
                    self.kind = created(id);
                    stack.initialized = 1;
                } else {
                    require(stack.initialized == 1, "invalid manifest length initialization");
                    if (!check && value.id > self.count)
                        throw ir::Error{3, m.token, ins.il, "manifest span exceeds owner", fn.origin};
                    self.count = value.id;
                    stack.initialized = 3;
                }
            }
        } else if (op == 0x28 || op == 0x6f || op == 0x73) {
            const auto& child = at(step.target).contract;
            const bool ctor = created(step.target) != K::Void;
            Args values{};
            for (auto i = child.parameters.size(); i > (ctor ? 1u : 0u); --i)
                values[i - 1] = stack.pop(child.parameters[i - 1]);
            if (!check && op == 0x6f && !ins.constraint && !values[0].id)
                throw ir::Error{6, m.token, ins.il, "System.NullReferenceException", fn.origin};
            if (step.target == Id::Lookup) {
                require(stack.initialized == 1 && stack.assigned == 15 &&
                        (check || (values[2].id == locals[1].id && values[1].id == locals[3].id &&
                                   values[1].id == args[1].id)), "resource call without valid pins");
                stack.initialized = 3;
            }
            const auto result = check ? Cell{ctor ? created(step.target) : child.result}
                                      : call(m, ins, step.target, values, *context, depth);
            if (step.target == Id::GetResource) {
                const auto index = values[2].id - 1;
                require(index < c.types.size() && c.types[index] == K::Int, "invalid resource out parameter");
                locals[index] = {K::Int, result.count};
                stack.assigned |= 1u << index;
            }
            if (result.kind != K::Void) push(result);
        } else if (op == 0x2e || (op >= 0x31 && op <= 0x34)) {
            bool taken = false;
            if (op == 0x2e || op == 0x33) {
                const auto rhs = stack.pop(K::Data);
                const auto lhs = stack.pop(K::Data);
                taken = (lhs.id == rhs.id) == (op == 0x2e);
            } else if (op == 0x34) {
                const auto base = stack.pop(K::Data);
                const auto end = stack.pop(K::DataEnd);
                require(check || base.id == end.id, "wrong resource pointer comparison");
                taken = end.offset >= base.offset;
            } else {
                require(stack.size, "missing resource guard");
                const auto kind = stack.cells[stack.size - 1].kind;
                require(kind == K::Int || (kind == K::Wide && op == 0x31), "invalid resource guard");
                const auto rhs = stack.pop(kind).id;
                const auto lhs = stack.pop(kind).id;
                taken = kind == K::Wide ? lhs <= rhs : op == 0x31
                    ? static_cast<int32_t>(lhs) <= static_cast<int32_t>(rhs)
                    : static_cast<int32_t>(lhs) < static_cast<int32_t>(rhs);
            }
            merge(ins.target);
            if (!check && taken) {
                next = ins.target;
                fallthrough = false;
            }
        } else if (op == 0x2b || op == 0x2c || op == 0x2d || op == 0x2f || op == 0x35 || op == 0x36) {
            bool taken = true;
            if (op == 0x2f || op == 0x35 || op == 0x36) {
                const auto rhs = stack.pop(K::Int).id;
                const auto lhs = stack.pop(K::Int).id;
                taken = op == 0x2f ? static_cast<int32_t>(lhs) >= static_cast<int32_t>(rhs) :
                        op == 0x35 ? lhs > rhs : lhs <= rhs;
            } else if (op != 0x2b) {
                require(stack.size != 0, "empty manifest branch");
                const auto kind = stack.cells[stack.size - 1].kind;
                require(kind == K::Text || kind == K::Type || kind == K::Int || kind == K::StringType || kind == K::Assembly,
                        "invalid manifest branch condition");
                taken = (stack.pop(kind).id != 0) == (op == 0x2d);
            }
            merge(ins.target);
            if (op == 0x2b || (!check && taken)) {
                next = ins.target;
                fallthrough = false;
            }
        } else if (op == 0x2a) {
            Cell result{};
            if (c.result != K::Void) result = stack.pop(c.result);
            if (created(id) != K::Void) {
                require(stack.initialized == 3, "uninitialized manifest span");
                result = self;
            }
            if (id == Id::GetResource)
                require(stack.initialized == 3 && !locals[1].id && !locals[3].id, "resource pins still live");
            if (id == Id::Initialize)
                require(stack.initialized == 63, "incomplete resource stream initialization");
            if (!check && id == Id::StreamCtor)
                result.id = context->invoke.publish(context->region, self.id);
            require(!stack.size, "invalid manifest return stack");
            if (!check) return result;
            fallthrough = false;
        } else if (op == 0x7a) {
            const auto exception = stack.pop(slice_source ? K::RangeError : K::Exception);
            require(stack.size == 0, "invalid manifest throw stack");
            if (!check) {
                if (slice_source) {
                    const bool actual = id == Id::ThrowNegativeInt || id == Id::ThrowGreaterInt;
                    throw LinkedStringSlice::Failure{{6, m.token, ins.il, "System.ArgumentOutOfRangeException", fn.origin},
                        exception.id, exception.count, exception.offset, actual};
                }
                context->invoke.raise_null(exception.id);
                throw ir::Error{3, m.token, ins.il, "unexpected manifest throw return", fn.origin};
            }
            fallthrough = false;
        } else {
            require(false, "unsupported manifest instruction");
        }
        if (fallthrough) merge(next);
        pc = check ? pc + 1 : next;
    }
    require(check, "manifest missing return");
    return {};
}

}  // namespace manifest_il

#include "vm/typed/linked_string_slice.inc"

struct LinkedManifest::Graph final : manifest_il::Program {
    using Program::Program;
};

LinkedManifest::LinkedManifest(const Module& core, uint32_t declaration)
    : graph_(std::make_shared<Graph>(core, declaration)) {}

const Method& LinkedManifest::target() const {
    return *graph_->at(graph_->root).function.method;
}

bool LinkedManifest::namespaced() const { return graph_->root == manifest_il::Id::Entry; }

const Image& LinkedManifest::image() const {
    return *graph_->at(graph_->root).function.origin;
}

size_t LinkedManifest::bytes() const { return graph_->bytes; }

uint32_t LinkedManifest::execute(uint32_t assembly, uint32_t type, uint32_t name, StringPool& strings,
                                 Chars& chars, uint64_t& budget, uint32_t depth, const Invoke& invoke,
                                 const Trace& trace) const {
    manifest_il::Context context{strings, chars, budget, invoke, trace, depth};
    manifest_il::Args arguments{};
    arguments[0].id = assembly;
    if (namespaced()) arguments[1].id = type;
    arguments[namespaced() ? 2 : 1].id = name;
    return graph_->evaluate(graph_->root, arguments, &context, depth).id;
}

}  // namespace novaclr::vm::typed
