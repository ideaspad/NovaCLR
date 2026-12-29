#include "vm/typed/linked_convert_hex.h"

#include "metadata/user_string.h"
#include "vm/typed/binary.h"
#include "vm/typed/char_span.h"
#include "vm/typed/linked_format.h"
#include "vm/typed/linked_signature.h"
#include "vm/typed/linked_span.h"
#include "vm/typed/static_interface_target.h"
#include "vm/typed/strings.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <map>
#include <utility>
#include <vector>

namespace novaclr::vm::typed {
namespace convert_hex_il {

constexpr uint32_t mask = 0xffffffu;
constexpr size_t max_stack = 8;
constexpr size_t max_locals = 4;
constexpr size_t max_args = 4;

static void require(bool ok, const char* reason) {
    if (!ok) throw metadata::ParseError{5, 0, reason};
}

enum class Slot : uint8_t {
    Void, Int, Wide, Native,
    Text, ByteArray,
    RosByte, RosChar, SpanByte, SpanChar,
    RosByteRef, RosCharRef, SpanByteRef, SpanCharRef,
    RosAny, RosAnyRef, SpanAny, SpanAnyRef,
    ByteRef, CharRef, ElemRef, IntRef,
    Pair, PairRef, ClosureObj, FuncPtr, SpanAction,
    Tuple, TupleRef, FieldPtr,
    StringType, RuntimeHandle, RuntimeHandleRef, TypeHandle, TypeHandleRef, TypeAddress,
    BoxInt,
    FormatError, NullError, RangeError
};
using K = Slot;
using BytesVec = std::vector<uint8_t>;
using Shape = std::vector<K>;

enum class Id : uint8_t {
    // 16 public System.Convert hexadecimal roots
    ToHexArray, ToHexArrayRange, ToHexSpan,
    ToHexLowerArray, ToHexLowerArrayRange, ToHexLowerSpan,
    TryToHexChars, TryToHexBytes, TryToHexLowerChars, TryToHexLowerBytes,
    FromHexString, FromHexCharSpan, FromHexByteSpan,
    FromHexStatusString, FromHexStatusCharSpan, FromHexStatusByteSpan,
    // Managed HexConverter callees
    HexToString, PairSetBytes, PairSetCasing, PairGetBytes, PairGetCasing,
    ClosureCctor, ClosureCtor, ObjectCtor, ClosureLambda,
    EncodeUtf16, EncodeUtf8, ToCharsBuffer, ToBytesBuffer,
    TryDecodeUtf16, TryDecodeUtf8, TryDecodeUtf16Scalar, TryDecodeUtf8Scalar,
    FromChar, CharToHexLookup,
    // Managed String / Type / MemoryExtensions / Math / Int32 / ValueTuple callees
    StringCreate, StringFastAlloc, StringRawData, StringLength,
    TypeHandleOf, TypeFromHandle, RuntimeGetHandle,
    RuntimeHandleCtor, RuntimeHandleToIntPtr, RuntimeHandleGetValue,
    TypeHandleCtor, TypeHandleAsMT,
    TypeGetIsValueType, RuntimeIsValueTypeImpl,
    RuntimeGetNativeTH, TypeHandleIsTypeDesc, MTGetIsValueType, GcKeepAlive,
    AsSpanString, IntIsEven, MathDivRem, ValueTupleCtor,
    // Managed ReadOnlySpan<T> / Span<T> callees
    RosCtorArray, RosCtorArrayRange, RosCtorPtrLen, RosCtorRefLen,
    RosGetItem, RosGetLength, RosSlice,
    SpanOpImplicit, SpanCtorArray, SpanCtorRefLen,
    SpanGetItem, SpanGetLength, SpanSlice,
    // Managed guard / ThrowHelper / SR callees
    NullThrowIfNull, NullThrow,
    ThrowHelperNullArg, ThrowHelperRangeArg, ThrowHelperGetArgName,
    ThrowHelperBadHexLen, ThrowHelperBadHexChar,
    SrBadHexLen, SrBadHexChar,
    RangeThrowIfNegative, RangeThrowIfGreater, RangeThrowNegative, RangeThrowGreater,
    IntIsNegative, IntCompareTo, SrMustBeNonNeg, SrMustBeLessEq,
    // Delegated verified sub-graphs (still emit enter/return managed frames)
    ArrayEmpty, GcAllocUninit,
    // Services & interface slot declarations (non-body / intrinsic boundaries)
    FirstService,
    StringFastAllocService = FirstService,
    Ssse3Supported, SpanActionCtor, SpanActionInvoke,
    ContainsRefs, UnsafeAdd, ArrayDataRef,
    SrGetResource, SrFormat2, SrFormat3,
    FormatCtor, NullCtor, RangeActualCtor, RangeParamCtor,
    ThrowRangeVoid, ThrowIndexVoid,
    TypeGetHandle, TypeIsValueTypeImpl, SignSlot, CompareSlot,
    Count
};

enum class FieldKind : uint8_t {
    None, StringEmpty, StringLength, StringFirst,
    BitConverterLittleEndian, LookupRva,
    PairBytes, PairCasing, ClosureInstance, ClosureAction,
    TupleItem1, TupleItem2,
    RosRef, RosLen, SpanRef, SpanLen,
    RuntimeType, TypeAddress, RuntimeAddress, MethodTableFlags
};

enum class SpanDomain : uint8_t {
    Empty, CallerByte, HeapByteArray, StaticTable, CallerChar, StringChars, PendingString
};

struct SpanData {
    SpanDomain domain = SpanDomain::Empty;
    uint32_t owner = 0;   // Heap byte[] ID, char[]/string owner ID, or 0 for caller view/table/pending
    uint32_t offset = 0;  // Element offset
    uint32_t length = 0;  // Element count
    bool writable = false;
    bool is_char = false;
    bool dest_view = false;  // true => host.dest_bytes / dest_chars; false => source
};

struct PairValue {
    SpanData bytes{};
    uint32_t casing = 0;
};

struct Contract {
    const char* owner = nullptr;
    const char* name = nullptr;
    uint16_t flags = 0;
    uint16_t impl = 0;
    BytesVec signature{};
    K result = K::Void;
    Shape parameters{};
    BytesVec locals{};
    Shape types{};
};

struct Step {
    Id target = Id::Count;
    FieldKind field = FieldKind::None;
    uint8_t elem_tag = 0;  // 5 = Byte, 3 = Char, 0x13 = !0, 0x1e = !!0
    uint32_t token = 0;    // raw operand for ldtoken / ldftn / ldsfld
    std::u16string literal;
};

struct Body {
    Function function;
    Contract contract{};
    std::vector<Step> steps;
    size_t dead_begin = 0;
    size_t dead_end = 0;
};

struct Cell {
    K kind = K::Void;
    uint32_t id = 0;
    uint32_t high = 0;
    uint32_t aux = 0;
    bool pending = false;
    SpanData span{};
};

struct VerifyState {
    bool reached = false;
    std::array<K, max_stack> stack{};
    size_t size = 0;
    uint32_t assigned = 0;
    uint32_t initialized = 0;
};

using Args = std::array<Cell, max_args>;

constexpr auto conv_type = "System.Convert";
constexpr auto hex_type = "System.HexConverter";
constexpr auto casing_type = "System.HexConverter+Casing";
constexpr auto pair_type = "System.HexConverter+SpanCasingPair";
constexpr auto closure_type = "System.HexConverter+<>c";
constexpr auto text_type = "System.String";
constexpr auto obj_type = "System.Object";
constexpr auto type_name = "System.Type";
constexpr auto runtime_type = "System.RuntimeType";
constexpr auto runtime_handle = "System.RuntimeTypeHandle";
constexpr auto type_handle = "System.Runtime.CompilerServices.TypeHandle";
constexpr auto method_table = "System.Runtime.CompilerServices.MethodTable";
constexpr auto unsafe_type = "System.Runtime.CompilerServices.Unsafe";
constexpr auto marshal_type = "System.Runtime.InteropServices.MemoryMarshal";
constexpr auto helpers_type = "System.Runtime.CompilerServices.RuntimeHelpers";
constexpr auto ros_type = "System.ReadOnlySpan`1";
constexpr auto span_type_name = "System.Span`1";
constexpr auto action_type = "System.Buffers.SpanAction`2";
constexpr auto status_type = "System.Buffers.OperationStatus";
constexpr auto tuple_type = "System.ValueTuple`2";
constexpr auto throw_helper = "System.ThrowHelper";
constexpr auto exc_arg_type = "System.ExceptionArgument";
constexpr auto null_exc = "System.ArgumentNullException";
constexpr auto range_exc = "System.ArgumentOutOfRangeException";
constexpr auto format_exc = "System.FormatException";
constexpr auto ssse3_type = "System.Runtime.Intrinsics.X86.Ssse3";

class Binding final {
public:
    explicit Binding(const Module& source) : core(source), tables(core.tables) {
        require(linked_core_module(core), "convert hex requires System.Private.CoreLib");
        for (const auto& entry : core.classes) {
            const auto row = entry.first & mask;
            const auto name = tables.string(tables.get(2, row, 1));
            if (entry.second.enclosing) {
                const auto parent = entry.second.enclosing & mask;
                if (tables.string(tables.get(2, parent, 2)) == "System" &&
                    tables.string(tables.get(2, parent, 1)) == "HexConverter" &&
                    (name == "Casing" || name == "SpanCasingPair" || name == "<>c")) {
                    require(names.emplace("System.HexConverter+" + std::string(name), entry.first).second,
                            "ambiguous HexConverter nested type");
                }
                continue;
            }
            const auto ns = tables.string(tables.get(2, row, 2));
            if (ns != "System" && ns != "System.Buffers" && ns != "System.Numerics" &&
                ns != "System.Reflection" && ns != "System.Runtime.CompilerServices" &&
                ns != "System.Runtime.InteropServices" && ns != "System.Runtime.Intrinsics.X86") continue;
            auto inserted = names.emplace(std::string(ns) + "." + std::string(name), entry.first);
            if (!inserted.second) inserted.first->second = 0;
        }
    }

    uint32_t owner(const char* name) const {
        const auto it = names.find(name);
        require(it != names.end() && it->second, "missing or ambiguous convert hex class");
        return it->second;
    }

    void append_coded(BytesVec& bytes, const char* name) const {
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

    BytesVec typed(BytesVec sig, const char* name, const BytesVec& suffix = {}) const {
        append_coded(sig, name);
        sig.insert(sig.end(), suffix.begin(), suffix.end());
        return sig;
    }

    BytesVec span_sig(const char* which, uint8_t elem) const {
        BytesVec sig{0x15, 0x11};
        append_coded(sig, which);
        sig.push_back(1);
        sig.push_back(elem);
        if (elem == 0x13 || elem == 0x1e) sig.push_back(0);
        return sig;
    }

    void append_span(BytesVec& sig, const char* which, uint8_t elem) const {
        const auto part = span_sig(which, elem);
        sig.insert(sig.end(), part.begin(), part.end());
    }

    bool matches(uint32_t table, uint32_t row, uint32_t column, const BytesVec& bytes) const {
        if (!row || row > tables.count(table)) return false;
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
                    "invalid or duplicate convert hex MethodDef");
            selected = &m;
        }
        require(selected != nullptr, "convert hex MethodDef not found");
        return *selected;
    }

    void body(Body& target, uint32_t max_il = 256) const {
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
                "invalid convert hex frame header");
        if (m.local_signature) {
            require(header.init_locals == m.init_locals && m.local_signature >> 24 == 17 &&
                    matches(17, m.local_signature & mask, 0, c.locals), "invalid convert hex locals");
        } else {
            require(c.locals.empty(), "missing convert hex locals");
        }
        decode(core, fn);
        require(!fn.code.empty(), "empty convert hex body");
        for (const auto& ins : fn.code) {
            const bool allowed_constraint =
                ins.constraint &&
                ((m.name == "ThrowIfNegative" && ins.op == 0x28) ||
                 (m.name == "ThrowIfGreaterThan" && ins.op == 0x6f)) &&
                ins.constraint >> 24 == 27 && matches(27, ins.constraint & mask, 0, {0x1e, 0});
            require((!ins.constraint || allowed_constraint) &&
                    !ins.tail && !ins.read_only && !ins.is_volatile && !ins.alignment,
                    "unsupported convert hex instruction prefix");
        }
    }

    uint32_t field(const char* declaring, const char* name, uint32_t flags, const BytesVec& sig) const {
        const auto token = owner(declaring);
        const auto row = token & mask;
        const auto first = tables.get(2, row, 4);
        const auto end = row == tables.count(2) ? tables.count(4) + 1 : tables.get(2, row + 1, 4);
        uint32_t result = 0;
        for (auto i = first; i < end; ++i) {
            if (tables.string(tables.get(4, i, 1)) != name) continue;
            require(!result && tables.get(4, i, 0) == flags && matches(4, i, 2, sig),
                    "invalid convert hex field declaration");
            result = 0x04000000u | i;
        }
        require(result != 0, "missing convert hex field declaration");
        return result;
    }

    uint8_t span_member_elem(uint32_t member, const char* which) const {
        if (member >> 24 != 10) return 0;
        const auto row = member & mask;
        if (!row || row > tables.count(10)) return 0;
        const auto parent = tables.get(10, row, 0);
        if ((parent & 7u) != 4) return 0;
        const auto spec = parent >> 3;
        for (const uint8_t elem : {uint8_t{5}, uint8_t{3}, uint8_t{0x13}}) {
            if (matches(27, spec, 0, span_sig(which, elem))) return elem;
        }
        return 0;
    }

    const Module& core;
    const metadata::Tables& tables;
    std::map<std::string, uint32_t> names;
};

struct PendingString {
    std::u16string text;
    std::vector<uint8_t> written;
    uint32_t written_count = 0;
    bool active = false;

    void allocate(StringPool& pool, uint32_t length) {
        if (active) throw StorageError{3, "overlapping convert hex string construction"};
        if (length > 8u * 1024u * 1024u) throw StorageError{7, "convert hex string length limit"};
        (void)pool;
        text.assign(length, u'\0');
        written.assign(length, 0);
        written_count = 0;
        active = true;
    }

    void write_char(uint32_t index, char16_t ch) {
        if (!active || index >= text.size()) throw StorageError{3, "convert hex string write out of bounds"};
        text[index] = ch;
        if (!written[index]) {
            written[index] = 1;
            ++written_count;
        }
    }

    uint32_t publish(StringPool& pool) {
        if (!active || written_count != text.size())
            throw StorageError{3, "incomplete string construction"};
        active = false;
        return pool.create(text);
    }
};

struct RuntimeContext {
    const LinkedConvertHex::Input& input;
    LinkedConvertHex::Host& host;
    const Module& core;
    const std::vector<uint8_t>& hex_table;
    PendingString pending{};
    std::vector<PairValue> pairs;
    std::vector<uint32_t> scratch_ints;
    std::array<uint32_t, 2> local_closure{};
};

static bool is_read_span(K k) { return k == K::RosByte || k == K::RosChar || k == K::RosAny; }
static bool is_write_span(K k) { return k == K::SpanByte || k == K::SpanChar || k == K::SpanAny; }
static bool is_read_ref(K k) { return k == K::RosByteRef || k == K::RosCharRef || k == K::RosAnyRef; }
static bool is_write_ref(K k) { return k == K::SpanByteRef || k == K::SpanCharRef || k == K::SpanAnyRef; }
static bool is_elem_ref(K k) { return k == K::ByteRef || k == K::CharRef || k == K::ElemRef; }

static bool slot_compat(K actual, K expected) {
    if (actual == expected) return true;
    if (expected == K::RosAny && is_read_span(actual)) return true;
    if (expected == K::SpanAny && is_write_span(actual)) return true;
    if (expected == K::RosAnyRef && is_read_ref(actual)) return true;
    if (expected == K::SpanAnyRef && is_write_ref(actual)) return true;
    if (expected == K::ElemRef && is_elem_ref(actual)) return true;
    if (actual == K::RosAny && is_read_span(expected)) return true;
    if (actual == K::SpanAny && is_write_span(expected)) return true;
    if (actual == K::ElemRef && is_elem_ref(expected)) return true;
    return false;
}

class Program final {
public:
    explicit Program(const Module& core_module) : core_(&core_module) {
        const Binding bind(core_module);
        const auto& t = bind.tables;

        // Verify core type hierarchy and nested types
        const auto obj_tok = bind.owner(obj_type);
        const auto val_tok = bind.owner("System.ValueType");
        const auto enum_tok = bind.owner("System.Enum");
        const auto obj_base = (obj_tok & mask) << 2;
        const auto val_base = (val_tok & mask) << 2;
        const auto enum_base = (enum_tok & mask) << 2;

        const auto conv_tok = bind.owner(conv_type);
        const auto hex_tok = bind.owner(hex_type);
        const auto casing_tok = bind.owner(casing_type);
        const auto pair_tok = bind.owner(pair_type);
        closure_type_tok = bind.owner(closure_type);
        string_type_tok = bind.owner(text_type);
        byte_type_tok = bind.owner("System.Byte");
        const auto ros_tok = bind.owner(ros_type);
        const auto span_tok = bind.owner(span_type_name);
        const auto action_tok = bind.owner(action_type);
        const auto status_tok = bind.owner(status_type);
        const auto tuple_tok = bind.owner(tuple_type);
        const auto rt_tok = bind.owner(runtime_type);
        const auto info_tok = bind.owner("System.Reflection.TypeInfo");

        require(t.get(2, conv_tok & mask, 0) == 0x100181u && t.get(2, conv_tok & mask, 3) == obj_base,
                "invalid System.Convert type");
        require(t.get(2, hex_tok & mask, 0) == 0x100180u && t.get(2, hex_tok & mask, 3) == obj_base,
                "invalid System.HexConverter type");
        require(t.get(2, casing_tok & mask, 0) == 0x102u && t.get(2, casing_tok & mask, 3) == enum_base,
                "invalid HexConverter+Casing enum");
        require(t.get(2, pair_tok & mask, 0) == 0x10010bu && t.get(2, pair_tok & mask, 3) == val_base,
                "invalid HexConverter+SpanCasingPair struct");
        require(t.get(2, closure_type_tok & mask, 0) == 0x102103u && t.get(2, closure_type_tok & mask, 3) == obj_base,
                "invalid HexConverter+<>c class");
        require(t.get(2, string_type_tok & mask, 0) == 0x102101u && t.get(2, string_type_tok & mask, 3) == obj_base,
                "invalid System.String type");
        require(t.get(2, ros_tok & mask, 0) == 0x100109u && t.get(2, ros_tok & mask, 3) == val_base,
                "invalid ReadOnlySpan type");
        require(t.get(2, span_tok & mask, 0) == 0x100109u && t.get(2, span_tok & mask, 3) == val_base,
                "invalid Span type");
        require(t.get(2, status_tok & mask, 0) == 0x101u && t.get(2, status_tok & mask, 3) == enum_base &&
                linked_enum_tag(core_module, status_tok) == 8,
                "invalid OperationStatus enum");
        (void)bind.field(casing_type, "value__", 0x606, {6, 9});
        require(t.get(2, tuple_tok & mask, 0) == 0x102101u && t.get(2, tuple_tok & mask, 3) == val_base,
                "invalid ValueTuple type");
        require(t.get(2, action_tok & mask, 0) == 0x101u &&
                t.get(2, action_tok & mask, 3) == ((bind.owner("System.MulticastDelegate") & mask) << 2),
                "invalid SpanAction delegate");
        require(core_module.classes.at(rt_tok).sealed &&
                t.get(2, rt_tok & mask, 3) == ((info_tok & mask) << 2) &&
                t.get(2, info_tok & mask, 3) == ((bind.owner(type_name) & mask) << 2),
                "invalid RuntimeType hierarchy");
        for (const auto* vt : {runtime_handle, type_handle, method_table, "System.Int32", "System.Char", "System.Byte"}) {
            const auto tok = bind.owner(vt);
            require(t.get(2, tok & mask, 3) == val_base && core_module.classes.at(tok).sealed,
                    "invalid value type hierarchy");
        }

        // Helper builders for signatures
        const auto add = [&](Id id, Contract c, uint32_t max_il = 256) {
            define(bind, id, std::move(c), max_il);
        };
        const auto ros_b = bind.span_sig(ros_type, 5);
        const auto ros_c = bind.span_sig(ros_type, 3);
        const auto sp_b = bind.span_sig(span_type_name, 5);
        const auto sp_c = bind.span_sig(span_type_name, 3);
        auto concat = [](BytesVec a, const BytesVec& b) {
            a.insert(a.end(), b.begin(), b.end());
            return a;
        };

        // 16 Public System.Convert Hex roots
        const BytesVec sig_str_rosb = concat({0, 1, 14}, ros_b);
        add(Id::ToHexArray, {conv_type, "ToHexString", 0x96, 0, {0, 1, 14, 0x1d, 5}, K::Text, {K::ByteArray}});
        add(Id::ToHexArrayRange, {conv_type, "ToHexString", 0x96, 0, {0, 3, 14, 0x1d, 5, 8, 8},
                                  K::Text, {K::ByteArray, K::Int, K::Int}});
        add(Id::ToHexSpan, {conv_type, "ToHexString", 0x96, 0, sig_str_rosb, K::Text, {K::RosByte}});
        add(Id::ToHexLowerArray, {conv_type, "ToHexStringLower", 0x96, 0, {0, 1, 14, 0x1d, 5}, K::Text, {K::ByteArray}});
        add(Id::ToHexLowerArrayRange, {conv_type, "ToHexStringLower", 0x96, 0, {0, 3, 14, 0x1d, 5, 8, 8},
                                       K::Text, {K::ByteArray, K::Int, K::Int}});
        add(Id::ToHexLowerSpan, {conv_type, "ToHexStringLower", 0x96, 0, sig_str_rosb, K::Text, {K::RosByte}});

        BytesVec sig_try_c = concat(concat({0, 3, 2}, ros_b), sp_c);
        sig_try_c.insert(sig_try_c.end(), {0x10, 8});
        BytesVec sig_try_b = concat(concat({0, 3, 2}, ros_b), sp_b);
        sig_try_b.insert(sig_try_b.end(), {0x10, 8});
        add(Id::TryToHexChars, {conv_type, "TryToHexString", 0x96, 0, sig_try_c,
                                K::Int, {K::RosByte, K::SpanChar, K::IntRef}});
        add(Id::TryToHexBytes, {conv_type, "TryToHexString", 0x96, 0, sig_try_b,
                                K::Int, {K::RosByte, K::SpanByte, K::IntRef}});
        add(Id::TryToHexLowerChars, {conv_type, "TryToHexStringLower", 0x96, 0, sig_try_c,
                                     K::Int, {K::RosByte, K::SpanChar, K::IntRef}});
        add(Id::TryToHexLowerBytes, {conv_type, "TryToHexStringLower", 0x96, 0, sig_try_b,
                                     K::Int, {K::RosByte, K::SpanByte, K::IntRef}});

        add(Id::FromHexString, {conv_type, "FromHexString", 0x96, 0, {0, 1, 0x1d, 5, 14}, K::ByteArray, {K::Text}});
        add(Id::FromHexCharSpan, {conv_type, "FromHexString", 0x96, 0, concat({0, 1, 0x1d, 5}, ros_c),
                                  K::ByteArray, {K::RosChar}, {7, 2, 0x1d, 5, 8}, {K::ByteArray, K::Int}});
        add(Id::FromHexByteSpan, {conv_type, "FromHexString", 0x96, 0, concat({0, 1, 0x1d, 5}, ros_b),
                                  K::ByteArray, {K::RosByte}, {7, 2, 0x1d, 5, 8}, {K::ByteArray, K::Int}});

        BytesVec sig_st_str = bind.typed({0, 4, 0x11}, status_type, {14});
        sig_st_str = concat(sig_st_str, sp_b);
        sig_st_str.insert(sig_st_str.end(), {0x10, 8, 0x10, 8});
        BytesVec sig_st_c = concat(concat(bind.typed({0, 4, 0x11}, status_type), ros_c), sp_b);
        sig_st_c.insert(sig_st_c.end(), {0x10, 8, 0x10, 8});
        BytesVec sig_st_b = concat(concat(bind.typed({0, 4, 0x11}, status_type), ros_b), sp_b);
        sig_st_b.insert(sig_st_b.end(), {0x10, 8, 0x10, 8});
        const BytesVec loc_status = bind.typed({7, 3, 8, 8, 0x11}, status_type);
        add(Id::FromHexStatusString, {conv_type, "FromHexString", 0x96, 0, sig_st_str,
                                      K::Int, {K::Text, K::SpanByte, K::IntRef, K::IntRef}});
        add(Id::FromHexStatusCharSpan, {conv_type, "FromHexString", 0x96, 0, sig_st_c,
                                        K::Int, {K::RosChar, K::SpanByte, K::IntRef, K::IntRef},
                                        loc_status, {K::Int, K::Int, K::Int}});
        add(Id::FromHexStatusByteSpan, {conv_type, "FromHexString", 0x96, 0, sig_st_b,
                                        K::Int, {K::RosByte, K::SpanByte, K::IntRef, K::IntRef},
                                        loc_status, {K::Int, K::Int, K::Int}});

        // Managed HexConverter callees
        BytesVec sig_hex_str = concat({0, 2, 14}, ros_b);
        sig_hex_str.push_back(0x11);
        bind.append_coded(sig_hex_str, casing_type);
        BytesVec loc_pairs{7, 2, 0x11};
        bind.append_coded(loc_pairs, pair_type);
        loc_pairs.push_back(0x11);
        bind.append_coded(loc_pairs, pair_type);
        add(Id::HexToString, {hex_type, "ToString", 0x96, 0, sig_hex_str,
                              K::Text, {K::RosByte, K::Int}, loc_pairs, {K::Pair, K::Pair}});
        add(Id::PairSetBytes, {pair_type, "set_Bytes", 0x886, 0, concat({0x20, 1, 1}, ros_b),
                               K::Void, {K::PairRef, K::RosByte}});
        add(Id::PairSetCasing, {pair_type, "set_Casing", 0x886, 0, bind.typed({0x20, 1, 1, 0x11}, casing_type),
                                K::Void, {K::PairRef, K::Int}});
        add(Id::PairGetBytes, {pair_type, "get_Bytes", 0x886, 0, concat({0x20, 0}, ros_b),
                               K::RosByte, {K::PairRef}});
        add(Id::PairGetCasing, {pair_type, "get_Casing", 0x886, 0, bind.typed({0x20, 0, 0x11}, casing_type),
                                K::Int, {K::PairRef}});
        add(Id::ClosureCctor, {closure_type, ".cctor", 0x1891, 0, {0, 0, 1}, K::Void, {}});
        add(Id::ClosureCtor, {closure_type, ".ctor", 0x1886, 0, {0x20, 0, 1}, K::Void, {K::ClosureObj}});
        add(Id::ObjectCtor, {obj_type, ".ctor", 0x1886, 0, {0x20, 0, 1}, K::Void, {K::ClosureObj}});
        BytesVec sig_lambda = concat({0x20, 2, 1}, sp_c);
        sig_lambda.push_back(0x11);
        bind.append_coded(sig_lambda, pair_type);
        add(Id::ClosureLambda, {closure_type, "<ToString>b__7_0", 0x83, 0, sig_lambda,
                                K::Void, {K::ClosureObj, K::SpanChar, K::Pair}});

        BytesVec sig_enc16 = concat(concat({0, 3, 1}, ros_b), sp_c);
        sig_enc16.push_back(0x11);
        bind.append_coded(sig_enc16, casing_type);
        BytesVec sig_enc8 = concat(concat({0, 3, 1}, ros_b), sp_b);
        sig_enc8.push_back(0x11);
        bind.append_coded(sig_enc8, casing_type);
        add(Id::EncodeUtf16, {hex_type, "EncodeToUtf16", 0x96, 0, sig_enc16,
                              K::Void, {K::RosByte, K::SpanChar, K::Int}, {7, 1, 8}, {K::Int}});
        add(Id::EncodeUtf8, {hex_type, "EncodeToUtf8", 0x96, 0, sig_enc8,
                             K::Void, {K::RosByte, K::SpanByte, K::Int}, {7, 1, 8}, {K::Int}});

        BytesVec sig_tcb = concat({0, 4, 1, 5}, sp_c);
        sig_tcb.insert(sig_tcb.end(), {8, 0x11});
        bind.append_coded(sig_tcb, casing_type);
        BytesVec sig_tbb = concat({0, 4, 1, 5}, sp_b);
        sig_tbb.insert(sig_tbb.end(), {8, 0x11});
        bind.append_coded(sig_tbb, casing_type);
        add(Id::ToCharsBuffer, {hex_type, "ToCharsBuffer", 0x96, 0x100, sig_tcb,
                                K::Void, {K::Int, K::SpanChar, K::Int, K::Int}, {7, 2, 9, 9}, {K::Int, K::Int}});
        add(Id::ToBytesBuffer, {hex_type, "ToBytesBuffer", 0x96, 0x100, sig_tbb,
                                K::Void, {K::Int, K::SpanByte, K::Int, K::Int}, {7, 2, 9, 9}, {K::Int, K::Int}});

        BytesVec sig_dec16 = concat(concat({0, 3, 2}, ros_c), sp_b);
        sig_dec16.insert(sig_dec16.end(), {0x10, 8});
        BytesVec sig_dec8 = concat(concat({0, 3, 2}, ros_b), sp_b);
        sig_dec8.insert(sig_dec8.end(), {0x10, 8});
        add(Id::TryDecodeUtf16, {hex_type, "TryDecodeFromUtf16", 0x96, 0, sig_dec16,
                                 K::Int, {K::RosChar, K::SpanByte, K::IntRef}});
        add(Id::TryDecodeUtf8, {hex_type, "TryDecodeFromUtf8", 0x96, 0, sig_dec8,
                                K::Int, {K::RosByte, K::SpanByte, K::IntRef}});
        add(Id::TryDecodeUtf16Scalar, {hex_type, "TryDecodeFromUtf16_Scalar", 0x91, 0, sig_dec16,
                                       K::Int, {K::RosChar, K::SpanByte, K::IntRef},
                                       {7, 4, 8, 8, 8, 8}, {K::Int, K::Int, K::Int, K::Int}});
        add(Id::TryDecodeUtf8Scalar, {hex_type, "TryDecodeFromUtf8_Scalar", 0x91, 0, sig_dec8,
                                      K::Int, {K::RosByte, K::SpanByte, K::IntRef},
                                      {7, 4, 8, 8, 8, 8}, {K::Int, K::Int, K::Int, K::Int}});
        add(Id::FromChar, {hex_type, "FromChar", 0x96, 0x100, {0, 1, 8, 8},
                           K::Int, {K::Int}, concat({7, 1}, ros_b), {K::RosByte}});
        add(Id::CharToHexLookup, {hex_type, "get_CharToHexLookup", 0x896, 0, concat({0, 0}, ros_b),
                                  K::RosByte, {}});
        require(linked_byte_table(core_module, *at(Id::CharToHexLookup).function.method, hex_table_) &&
                hex_table_.bytes.size() == 256, "invalid CharToHexLookup table");
        bytes += hex_table_.bytes.size();

        // String / Type / MemoryExtensions / Math / Int32 / ValueTuple callees
        BytesVec sig_str_create = bind.typed({0x10, 1, 3, 14, 8, 0x1e, 0, 0x15, 0x12}, action_type, {2, 3, 0x1e, 0});
        add(Id::StringCreate, {text_type, "Create", 0x96, 0, sig_str_create,
                               K::Text, {K::Int, K::Pair, K::SpanAction}, {7, 1, 14}, {K::Text}});
        add(Id::StringFastAlloc, {text_type, "FastAllocateString", 0x93, 0, {0, 1, 14, 0x18},
                                  K::Text, {K::Native}, bind.typed({7, 1, 0x11}, type_handle), {K::TypeHandle}});
        add(Id::StringRawData, {text_type, "GetRawStringData", 0x83, 0, {0x20, 0, 0x10, 3},
                                K::CharRef, {K::Text}});
        add(Id::StringLength, {text_type, "get_Length", 0x886, 0, {0x20, 0, 8}, K::Int, {K::Text}});
        add(Id::TypeHandleOf, {type_handle, "TypeHandleOf", 0x96, 0x100,
                               bind.typed({0x10, 1, 0, 0x11}, type_handle), K::TypeHandle, {}});
        add(Id::TypeFromHandle, {type_name, "GetTypeFromHandle", 0x96, 0,
                                 bind.typed(bind.typed({0, 1, 0x12}, type_name, {0x11}), runtime_handle),
                                 K::StringType, {K::RuntimeHandle}});
        const auto type_getter = bind.typed({0x20, 0, 0x11}, runtime_handle);
        add(Id::TypeGetHandle, {type_name, "get_TypeHandle", 0x9c6, 0, type_getter, K::RuntimeHandle, {K::StringType}});
        add(Id::RuntimeGetHandle, {runtime_type, "get_TypeHandle", 0x8c6, 0, type_getter,
                                   K::RuntimeHandle, {K::StringType}});
        add(Id::RuntimeHandleCtor, {runtime_handle, ".ctor", 0x1883, 0,
                                    bind.typed({0x20, 1, 1, 0x12}, runtime_type),
                                    K::Void, {K::RuntimeHandleRef, K::StringType}});
        add(Id::RuntimeHandleToIntPtr, {runtime_handle, "ToIntPtr", 0x96, 0,
                                        bind.typed({0, 1, 0x18, 0x11}, runtime_handle),
                                        K::TypeAddress, {K::RuntimeHandle}});
        add(Id::RuntimeHandleGetValue, {runtime_handle, "get_Value", 0x886, 0, {0x20, 0, 0x18},
                                        K::TypeAddress, {K::RuntimeHandleRef}});
        add(Id::TypeHandleCtor, {type_handle, ".ctor", 0x1886, 0x100, {0x20, 1, 1, 0xf, 1},
                                 K::Void, {K::TypeHandleRef, K::TypeAddress}});
        add(Id::TypeHandleAsMT, {type_handle, "AsMethodTable", 0x86, 0x100,
                                 bind.typed({0x20, 0, 0xf, 0x11}, method_table),
                                 K::TypeAddress, {K::TypeHandleRef}});

        add(Id::TypeGetIsValueType, {type_name, "get_IsValueType", 0x886, 0, {0x20, 0, 2}, K::Int, {K::StringType}});
        add(Id::TypeIsValueTypeImpl, {type_name, "IsValueTypeImpl", 0x1c4, 0, {0x20, 0, 2}, K::Int, {K::StringType}});
        add(Id::RuntimeIsValueTypeImpl, {runtime_type, "IsValueTypeImpl", 0xc4, 0, {0x20, 0, 2},
                                         K::Int, {K::StringType}, bind.typed({7, 1, 0x11}, type_handle),
                                         {K::TypeHandle}});
        add(Id::RuntimeGetNativeTH, {runtime_type, "GetNativeTypeHandle", 0x83, 0,
                                     bind.typed({0x20, 0, 0x11}, type_handle), K::TypeHandle, {K::StringType}});
        add(Id::TypeHandleIsTypeDesc, {type_handle, "get_IsTypeDesc", 0x886, 0x100, {0x20, 0, 2},
                                       K::Int, {K::TypeHandleRef}});
        add(Id::MTGetIsValueType, {method_table, "get_IsValueType", 0x886, 0, {0x20, 0, 2},
                                   K::Int, {K::TypeAddress}});
        add(Id::GcKeepAlive, {"System.GC", "KeepAlive", 0x96, 8, {0, 1, 1, 28}, K::Void, {K::StringType}});

        BytesVec sig_as_span = concat({0, 1}, ros_c);
        sig_as_span.push_back(14);
        add(Id::AsSpanString, {"System.MemoryExtensions", "AsSpan", 0x96, 0x100, sig_as_span,
                               K::RosChar, {K::Text}, concat({7, 1}, ros_c), {K::RosChar}});
        add(Id::IntIsEven, {"System.Int32", "IsEvenInteger", 0x96, 0, {0, 1, 2, 8}, K::Int, {K::Int}});
        add(Id::MathDivRem, {"System.Math", "DivRem", 0x96, 0x100,
                             bind.typed({0, 2, 0x15, 0x11}, tuple_type, {2, 8, 8, 8, 8}),
                             K::Tuple, {K::Int, K::Int}, {7, 1, 8}, {K::Int}});
        add(Id::ValueTupleCtor, {tuple_type, ".ctor", 0x1886, 0, {0x20, 2, 1, 0x13, 0, 0x13, 1},
                                 K::Void, {K::TupleRef, K::Int, K::Int}});

        // ReadOnlySpan<T> / Span<T>
        add(Id::RosCtorArray, {ros_type, ".ctor", 0x1886, 0x100, {0x20, 1, 1, 0x1d, 0x13, 0},
                               K::Void, {K::RosAnyRef, K::ByteArray}});
        add(Id::RosCtorArrayRange, {ros_type, ".ctor", 0x1886, 0x100, {0x20, 3, 1, 0x1d, 0x13, 0, 8, 8},
                                    K::Void, {K::RosAnyRef, K::ByteArray, K::Int, K::Int}});
        add(Id::RosCtorPtrLen, {ros_type, ".ctor", 0x1886, 0x100, {0x20, 2, 1, 0xf, 1, 8},
                                K::Void, {K::RosAnyRef, K::FieldPtr, K::Int}});
        add(Id::RosCtorRefLen, {ros_type, ".ctor", 0x1883, 0x100, {0x20, 2, 1, 0x10, 0x13, 0, 8},
                                K::Void, {K::RosAnyRef, K::ElemRef, K::Int}});
        add(Id::RosGetItem, {ros_type, "get_Item", 0x886, 0x100,
                             bind.typed({0x20, 1, 0x1f}, "System.Runtime.InteropServices.InAttribute",
                                        {0x10, 0x13, 0, 8}),
                             K::ElemRef, {K::RosAnyRef, K::Int}});
        add(Id::RosGetLength, {ros_type, "get_Length", 0x886, 0, {0x20, 0, 8}, K::Int, {K::RosAnyRef}});
        BytesVec sig_ros_slice = concat({0x20, 2}, bind.span_sig(ros_type, 0x13));
        sig_ros_slice.insert(sig_ros_slice.end(), {8, 8});
        add(Id::RosSlice, {ros_type, "Slice", 0x86, 0x100, sig_ros_slice, K::RosAny, {K::RosAnyRef, K::Int, K::Int}});

        BytesVec sig_sp_imp = concat({0, 1}, bind.span_sig(span_type_name, 0x13));
        sig_sp_imp.insert(sig_sp_imp.end(), {0x1d, 0x13, 0});
        add(Id::SpanOpImplicit, {span_type_name, "op_Implicit", 0x896, 0, sig_sp_imp, K::SpanAny, {K::ByteArray}});
        add(Id::SpanCtorArray, {span_type_name, ".ctor", 0x1886, 0x100, {0x20, 1, 1, 0x1d, 0x13, 0},
                                K::Void, {K::SpanAnyRef, K::ByteArray}});
        add(Id::SpanCtorRefLen, {span_type_name, ".ctor", 0x1883, 0x100, {0x20, 2, 1, 0x10, 0x13, 0, 8},
                                 K::Void, {K::SpanAnyRef, K::ElemRef, K::Int}});
        add(Id::SpanGetItem, {span_type_name, "get_Item", 0x886, 0x100, {0x20, 1, 0x10, 0x13, 0, 8},
                              K::ElemRef, {K::SpanAnyRef, K::Int}});
        add(Id::SpanGetLength, {span_type_name, "get_Length", 0x886, 0, {0x20, 0, 8}, K::Int, {K::SpanAnyRef}});
        BytesVec sig_sp_slice = concat({0x20, 2}, bind.span_sig(span_type_name, 0x13));
        sig_sp_slice.insert(sig_sp_slice.end(), {8, 8});
        add(Id::SpanSlice, {span_type_name, "Slice", 0x86, 0x100, sig_sp_slice,
                            K::SpanAny, {K::SpanAnyRef, K::Int, K::Int}});

        // Guards / ThrowHelper / SR
        add(Id::NullThrowIfNull, {null_exc, "ThrowIfNull", 0x96, 0, {0, 2, 1, 28, 14}, K::Void, {K::ByteArray, K::Text}});
        add(Id::NullThrow, {null_exc, "Throw", 0x93, 0, {0, 1, 1, 14}, K::Void, {K::Text}});
        add(Id::ThrowHelperNullArg, {throw_helper, "ThrowArgumentNullException", 0x93, 0,
                                     bind.typed({0, 1, 1, 0x11}, exc_arg_type), K::Void, {K::Int}});
        add(Id::ThrowHelperRangeArg, {throw_helper, "ThrowArgumentOutOfRangeException", 0x93, 0,
                                      bind.typed({0, 1, 1, 0x11}, exc_arg_type), K::Void, {K::Int}});
        add(Id::ThrowHelperGetArgName, {throw_helper, "GetArgumentName", 0x91, 0,
                                        bind.typed({0, 1, 14, 0x11}, exc_arg_type), K::Text, {K::Int}}, 1536);
        add(Id::ThrowHelperBadHexLen, {throw_helper, "ThrowFormatException_BadHexLength", 0x93, 0, {0, 0, 1}, K::Void, {}});
        add(Id::ThrowHelperBadHexChar, {throw_helper, "ThrowFormatException_BadHexChar", 0x93, 0, {0, 0, 1}, K::Void, {}});
        add(Id::SrBadHexLen, {"System.SR", "get_Format_BadHexLength", 0x893, 0, {0, 0, 14}, K::Text, {}});
        add(Id::SrBadHexChar, {"System.SR", "get_Format_BadHexChar", 0x893, 0, {0, 0, 14}, K::Text, {}});

        const BytesVec sig_neg{0x10, 1, 2, 1, 0x1e, 0, 14};
        const BytesVec sig_gt{0x10, 1, 3, 1, 0x1e, 0, 0x1e, 0, 14};
        add(Id::RangeThrowIfNegative, {range_exc, "ThrowIfNegative", 0x96, 0, sig_neg, K::Void, {K::Int, K::Text}});
        add(Id::RangeThrowIfGreater, {range_exc, "ThrowIfGreaterThan", 0x96, 0, sig_gt, K::Void, {K::Int, K::Int, K::Text}});
        add(Id::RangeThrowNegative, {range_exc, "ThrowNegative", 0x91, 0, sig_neg, K::Void, {K::Int, K::Text}});
        add(Id::RangeThrowGreater, {range_exc, "ThrowGreater", 0x91, 0, sig_gt, K::Void, {K::Int, K::Int, K::Text}});
        add(Id::IntIsNegative, {"System.Int32", "IsNegative", 0x96, 0, {0, 1, 2, 8}, K::Int, {K::Int}});
        add(Id::IntCompareTo, {"System.Int32", "CompareTo", 0x1e6, 0, {0x20, 1, 8, 8}, K::Int, {K::IntRef, K::Int}});
        add(Id::SrMustBeNonNeg, {"System.SR", "get_ArgumentOutOfRange_Generic_MustBeNonNegative", 0x893, 0,
                                 {0, 0, 14}, K::Text, {}});
        add(Id::SrMustBeLessEq, {"System.SR", "get_ArgumentOutOfRange_Generic_MustBeLessOrEqual", 0x893, 0,
                                 {0, 0, 14}, K::Text, {}});

        // Delegated verified sub-graphs (Array.Empty<byte>, GC.AllocateUninitializedArray<byte>)
        add(Id::ArrayEmpty, {"System.Array", "Empty", 0x96, 0, {0x10, 1, 0, 0x1d, 0x1e, 0}, K::ByteArray, {}});
        add(Id::GcAllocUninit, {"System.GC", "AllocateUninitializedArray", 0x96, 0x100,
                                {0x10, 1, 2, 0x1d, 0x1e, 0, 8, 2}, K::ByteArray, {K::Int, K::Int}});
        array_empty_ = std::make_unique<LinkedArrayEmpty>(
            core_module, at(Id::ArrayEmpty).function.method->token, bind.owner("System.Array"), Kind::ByteArray);
        gc_alloc_ = std::make_unique<LinkedStreamArray>(core_module, *at(Id::GcAllocUninit).function.method);
        bytes += array_empty_->bytes() + gc_alloc_->bytes();

        // Services & interface slot declarations
        add(Id::StringFastAllocService, {text_type, "FastAllocateString", 0x93, 0x1000,
                                         bind.typed({0, 2, 14, 0xf, 0x11}, method_table, {0x18}),
                                         K::Text, {K::TypeAddress, K::Native}});
        require(!at(Id::StringFastAllocService).function.method->rva, "invalid string allocator service");
        add(Id::Ssse3Supported, {ssse3_type, "get_IsSupported", 0x896, 0, {0, 0, 2}, K::Int, {}});
        add(Id::SpanActionCtor, {action_type, ".ctor", 0x1886, 3, {0x20, 2, 1, 28, 0x18},
                                 K::SpanAction, {K::ClosureObj, K::FuncPtr}});
        BytesVec sig_act_inv = concat({0x20, 2, 1}, bind.span_sig(span_type_name, 0x13));
        sig_act_inv.insert(sig_act_inv.end(), {0x13, 1});
        add(Id::SpanActionInvoke, {action_type, "Invoke", 0x1c6, 3, sig_act_inv,
                                   K::Void, {K::SpanAction, K::SpanChar, K::Pair}});
        require(!at(Id::SpanActionCtor).function.method->rva && !at(Id::SpanActionInvoke).function.method->rva,
                "invalid SpanAction runtime methods");
        add(Id::ContainsRefs, {helpers_type, "IsReferenceOrContainsReferences", 0x96, 0, {0x10, 1, 0, 2}, K::Int, {}});
        add(Id::UnsafeAdd, {unsafe_type, "Add", 0x96, 0x100, {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x18},
                            K::ElemRef, {K::ElemRef, K::Native}});
        add(Id::ArrayDataRef, {marshal_type, "GetArrayDataReference", 0x96, 0,
                               {0x10, 1, 1, 0x10, 0x1e, 0, 0x1d, 0x1e, 0}, K::ByteRef, {K::ByteArray}});
        add(Id::SrGetResource, {"System.SR", "GetResourceString", 0x93, 0, {0, 1, 14, 14}, K::Text, {K::Text}});
        add(Id::SrFormat2, {"System.SR", "Format", 0x93, 0, {0, 3, 14, 14, 28, 28},
                            K::Text, {K::Text, K::Text, K::BoxInt}});
        add(Id::SrFormat3, {"System.SR", "Format", 0x93, 0, {0, 4, 14, 14, 28, 28, 28},
                            K::Text, {K::Text, K::Text, K::BoxInt, K::BoxInt}});
        add(Id::FormatCtor, {format_exc, ".ctor", 0x1886, 0, {0x20, 1, 1, 14}, K::FormatError, {K::Text}});
        add(Id::NullCtor, {null_exc, ".ctor", 0x1886, 0, {0x20, 1, 1, 14}, K::NullError, {K::Text}});
        add(Id::RangeActualCtor, {range_exc, ".ctor", 0x1886, 0, {0x20, 3, 1, 14, 28, 14},
                                  K::RangeError, {K::Text, K::BoxInt, K::Text}});
        add(Id::RangeParamCtor, {range_exc, ".ctor", 0x1886, 0, {0x20, 1, 1, 14}, K::RangeError, {K::Text}});
        add(Id::ThrowRangeVoid, {throw_helper, "ThrowArgumentOutOfRangeException", 0x93, 0, {0, 0, 1}, K::Void, {}});
        add(Id::ThrowIndexVoid, {throw_helper, "ThrowIndexOutOfRangeException", 0x93, 0, {0, 0, 1}, K::Void, {}});
        add(Id::SignSlot, {"System.Numerics.INumberBase`1", "IsNegative", 0x4d6, 0,
                           {0, 1, 2, 0x13, 0}, K::Int, {K::Int}});
        add(Id::CompareSlot, {"System.IComparable`1", "CompareTo", 0x5c6, 0,
                              {0x20, 1, 8, 0x13, 0}, K::Int, {K::IntRef, K::Int}});

        // Validate generic constraints for ThrowIfNegative<int> / ThrowIfGreaterThan<int>
        metadata::TypeNode i4_node;
        i4_node.kind = metadata::ElementType::I4;
        for (const auto id : {Id::RangeThrowIfNegative, Id::RangeThrowIfGreater,
                              Id::RangeThrowNegative, Id::RangeThrowGreater}) {
            metadata::validate_generic_method_constraints(
                core_module.pe, t, at(id).function.method->token, {}, {i4_node});
        }

        // Bind fields
        f_string_empty_ = bind.field(text_type, "Empty", 0x36, {6, 14});
        f_string_len_ = bind.field(text_type, "_stringLength", 0xa1, {6, 8});
        f_string_first_ = bind.field(text_type, "_firstChar", 0x81, {6, 3});
        f_little_endian_ = bind.field("System.BitConverter", "IsLittleEndian", 0x36, {6, 2});
        f_pair_bytes_ = bind.field(pair_type, "<Bytes>k__BackingField", 1, concat({6}, ros_b));
        f_pair_casing_ = bind.field(pair_type, "<Casing>k__BackingField", 1, bind.typed({6, 0x11}, casing_type));
        f_closure_9_ = bind.field(closure_type, "<>9", 0x36, bind.typed({6, 0x12}, closure_type));
        BytesVec sig_act_field = bind.typed({6, 0x15, 0x12}, action_type, {2, 3, 0x11});
        bind.append_coded(sig_act_field, pair_type);
        f_closure_action_ = bind.field(closure_type, "<>9__7_0", 0x16, sig_act_field);
        f_handle_type_ = bind.field(runtime_handle, "m_type", 3, bind.typed({6, 0x12}, runtime_type));
        f_th_addr_ = bind.field(type_handle, "m_asTAddr", 0x21, {6, 0xf, 1});
        f_rt_handle_ = bind.field(runtime_type, "m_handle", 3, {6, 0x18});
        f_mt_flags_ = bind.field(method_table, "Flags", 1, {6, 9});
        (void)bind.field(ros_type, "_reference", 0x23, {6, 0x10, 0x13, 0});
        (void)bind.field(ros_type, "_length", 0x21, {6, 8});
        (void)bind.field(span_type_name, "_reference", 0x23, {6, 0x10, 0x13, 0});
        (void)bind.field(span_type_name, "_length", 0x21, {6, 8});
        (void)bind.field(tuple_type, "Item1", 6, {6, 0x13, 0});
        (void)bind.field(tuple_type, "Item2", 6, {6, 0x13, 1});

        // Validate every managed body and build step table
        validate_all(bind);
    }

    const Body& at(Id id) const { return nodes_.at(static_cast<size_t>(id)); }
    const Module& core() const { return *core_; }
    const LinkedArrayEmpty& array_empty() const { return *array_empty_; }
    const LinkedStreamArray& gc_alloc() const { return *gc_alloc_; }
    const std::vector<uint8_t>& hex_table() const { return hex_table_.bytes; }

    size_t bytes = 0;
    uint32_t string_type_tok = 0;
    uint32_t byte_type_tok = 0;
    uint32_t closure_type_tok = 0;

    Cell execute_body(Id id, Args args, RuntimeContext& ctx, uint32_t depth, uint8_t closed_elem = 0) const;

private:
    void define(const Binding& bind, Id id, Contract c, uint32_t max_il) {
        auto& node = nodes_.at(static_cast<size_t>(id));
        node.function.method = &bind.method(c);
        node.function.origin = &bind.core.image;
        node.function.owner = bind.owner(c.owner);
        node.contract = std::move(c);
        if (id < Id::ArrayEmpty) {
            bind.body(node, max_il);
            bytes += node.function.method->il_size;
        }
    }

    void mark_dead_regions(const Binding& bind) {
        const auto is_brfalse = [](uint32_t op) { return op == 0x2c || op == 0x39; };
        const auto is_brtrue = [](uint32_t op) { return op == 0x2d || op == 0x3a; };
        const auto ssse3_tok = at(Id::Ssse3Supported).function.method->token;
        const auto is_td_tok = at(Id::TypeHandleIsTypeDesc).function.method->token;
        const auto is_vt_tok = at(Id::TypeGetIsValueType).function.method->token;
        const auto contains_tok = at(Id::ContainsRefs).function.method->token;

        // 1. EncodeToUtf16 & EncodeToUtf8: ldc.i4.0; pop; call Ssse3::get_IsSupported; brfalse -> scalar
        for (const auto id : {Id::EncodeUtf16, Id::EncodeUtf8}) {
            auto& node = nodes_.at(static_cast<size_t>(id));
            const auto& code = node.function.code;
            require(code.size() > 5 && code[0].op == 0x16 && code[1].op == 0x26 &&
                    code[2].op == 0x28 && code[2].operand == ssse3_tok && is_brfalse(code[3].op) &&
                    code[3].target > 4 && code[3].target < code.size(),
                    "invalid EncodeTo SIMD guard");
            node.dead_begin = 4;
            node.dead_end = code[3].target;
        }

        // 2. TryDecodeFromUtf16 & TryDecodeFromUtf8:
        //    ldsfld IsLittleEndian; pop; call Ssse3::get_IsSupported; brtrue -> 8;
        //    ldc.i4.0; pop; ldc.i4.0; brfalse -> scalar
        for (const auto id : {Id::TryDecodeUtf16, Id::TryDecodeUtf8}) {
            auto& node = nodes_.at(static_cast<size_t>(id));
            const auto& code = node.function.code;
            require(code.size() > 9 && code[0].op == 0x7e && code[0].operand == f_little_endian_ &&
                    code[1].op == 0x26 && code[2].op == 0x28 && code[2].operand == ssse3_tok &&
                    is_brtrue(code[3].op) && code[3].target == 8 &&
                    code[4].op == 0x16 && code[5].op == 0x26 && code[6].op == 0x16 &&
                    is_brfalse(code[7].op) && code[7].target > 8 && code[7].target < code.size(),
                    "invalid TryDecode SIMD guard");
            node.dead_begin = 8;
            node.dead_end = code[7].target;
        }

        // 3. RuntimeType::IsValueTypeImpl: GetNativeTypeHandle -> get_IsTypeDesc -> brfalse -> MethodTable
        {
            auto& node = nodes_.at(static_cast<size_t>(Id::RuntimeIsValueTypeImpl));
            const auto& code = node.function.code;
            require(code.size() > 7 && code[4].op == 0x28 && code[4].operand == is_td_tok &&
                    is_brfalse(code[5].op) && code[5].target > 6 && code[5].target < code.size(),
                    "invalid IsValueTypeImpl guard");
            node.dead_begin = 6;
            node.dead_end = code[5].target;
        }

        // 4. ReadOnlySpan<T>::.ctor(void*, int): call IsReferenceOrContainsReferences -> brfalse -> length check
        {
            auto& node = nodes_.at(static_cast<size_t>(Id::RosCtorPtrLen));
            const auto& code = node.function.code;
            require(code.size() > 3 && code[0].op == 0x28 && code[0].operand >> 24 == 43 &&
                    (bind.tables.get(43, code[0].operand & mask, 0) >> 1) == (contains_tok & mask) &&
                    is_brfalse(code[1].op) && code[1].target > 2 && code[1].target < code.size(),
                    "invalid ReadOnlySpan ptr ctor guard");
            node.dead_begin = 2;
            node.dead_end = code[1].target;
        }

        // 5. Span<T>::.ctor(T[]): null check -> ldtoken T -> GetTypeFromHandle -> get_IsValueType -> brtrue -> store
        {
            auto& node = nodes_.at(static_cast<size_t>(Id::SpanCtorArray));
            const auto& code = node.function.code;
            require(code.size() > 10 && code[7].op == 0x28 && code[7].operand == is_vt_tok &&
                    is_brtrue(code[8].op) && code[8].target > 9 && code[8].target < code.size(),
                    "invalid Span array ctor value type guard");
            node.dead_begin = 9;
            node.dead_end = code[8].target;
        }
    }

    Step resolve_call(const Binding& bind, Id caller, const Instruction& ins) const {
        const auto token = ins.operand;
        const auto row = token & mask;
        const auto& t = bind.tables;
        Step step;
        step.token = token;

        // Constrained Int32 calls in ThrowIfNegative / ThrowIfGreaterThan
        if (ins.constraint) {
            const bool compare = caller == Id::RangeThrowIfGreater;
            const auto& slot_c = at(compare ? Id::CompareSlot : Id::SignSlot).contract;
            require((compare || caller == Id::RangeThrowIfNegative) && token >> 24 == 10 &&
                    ins.op == (compare ? 0x6fu : 0x28u), "invalid closed Int32 call");
            const auto parent = t.get(10, row, 0);
            require((parent & 7u) == 4 &&
                    bind.matches(27, parent >> 3, 0, bind.typed({0x15, 0x12}, slot_c.owner, {1, 0x1e, 0})) &&
                    t.string(t.get(10, row, 1)) == slot_c.name && bind.matches(10, row, 2, slot_c.signature),
                    "invalid constrained Int32 slot");
            metadata::TypeNode i4;
            i4.kind = metadata::ElementType::I4;
            auto decl = metadata::close_method_spec(bind.core.pe, t, token, {}, {i4});
            const auto* slot_m = at(compare ? Id::CompareSlot : Id::SignSlot).function.method;
            require(decl.origin.mvid == bind.core.image.mvid && decl.origin.token == token &&
                    decl.referenced_type == decl.declaring_type && decl.method_token == slot_m->token &&
                    decl.arguments.empty() && decl.declaring_arguments.size() == 1 &&
                    decl.declaring_arguments.front().kind == i4.kind, "wrong closed Int32 declaration");
            if (!compare) {
                decl.target_mvid = bind.core.image.mvid;
                decl.target_assembly = bind.core.image.assembly_identity;
                const auto resolved = static_interface_target(bind.core, decl, i4.kind);
                require(resolved.image == &bind.core.image &&
                        resolved.method == at(Id::IntIsNegative).function.method &&
                        resolved.arguments.empty(), "wrong closed Int32.IsNegative");
                step.target = Id::IntIsNegative;
                return step;
            }
            const auto int_row = bind.owner("System.Int32") & mask;
            const auto iface = bind.typed({0x15, 0x12}, slot_c.owner, {1, 8});
            uint32_t impls = 0;
            for (uint32_t i = 1; i <= t.count(9); ++i) {
                if (t.get(9, i, 0) != int_row) continue;
                const auto coded = t.get(9, i, 1);
                if ((coded & 3u) == 2 && bind.matches(27, coded >> 2, 0, iface)) ++impls;
            }
            require(impls == 1, "invalid Int32 IComparable interface");
            for (uint32_t i = 1; i <= t.count(25); ++i) {
                if (t.get(25, i, 0) != int_row) continue;
                const auto coded = t.get(25, i, 2);
                require((coded & 1u) ? t.string(t.get(10, coded >> 1, 1)) != slot_c.name
                                     : (coded >> 1) != (slot_m->token & mask),
                        "unexpected Int32.CompareTo override");
            }
            step.target = Id::IntCompareTo;
            return step;
        }

        if (token >> 24 == 6) {
            for (size_t i = 0; i < static_cast<size_t>(Id::SignSlot); ++i) {
                if (nodes_[i].function.method && nodes_[i].function.method->token == token) {
                    step.target = static_cast<Id>(i);
                    break;
                }
            }
            if (step.target == Id::TypeGetHandle) step.target = Id::RuntimeGetHandle;
            else if (step.target == Id::TypeIsValueTypeImpl) step.target = Id::RuntimeIsValueTypeImpl;
            else require(step.target != Id::RuntimeGetHandle && step.target != Id::RuntimeIsValueTypeImpl,
                         "expected virtual declaration");
        } else if (token >> 24 == 10) {
            const auto member = t.string(t.get(10, row, 1));
            const auto parent = t.get(10, row, 0);
            require((parent & 7u) == 4, "expected TypeSpec MemberRef");
            const auto spec = parent >> 3;
            if (const auto elem = bind.span_member_elem(token, ros_type)) {
                step.elem_tag = elem;
                for (const auto cand : {Id::RosCtorArray, Id::RosCtorArrayRange, Id::RosCtorPtrLen,
                                        Id::RosCtorRefLen, Id::RosGetItem, Id::RosGetLength, Id::RosSlice}) {
                    const auto& c = at(cand).contract;
                    if (member == c.name && bind.matches(10, row, 2, c.signature)) {
                        step.target = cand;
                        break;
                    }
                }
            } else if (const auto span_elem = bind.span_member_elem(token, span_type_name)) {
                step.elem_tag = span_elem;
                for (const auto cand : {Id::SpanOpImplicit, Id::SpanCtorArray, Id::SpanCtorRefLen,
                                        Id::SpanGetItem, Id::SpanGetLength, Id::SpanSlice}) {
                    const auto& c = at(cand).contract;
                    if (member == c.name && bind.matches(10, row, 2, c.signature)) {
                        step.target = cand;
                        break;
                    }
                }
            } else if (member == ".ctor" && bind.matches(27, spec, 0, bind.typed({0x15, 0x11}, tuple_type, {2, 8, 8})) &&
                       bind.matches(10, row, 2, at(Id::ValueTupleCtor).contract.signature)) {
                step.target = Id::ValueTupleCtor;
            } else if (member == ".ctor") {
                BytesVec act_spec = bind.typed({0x15, 0x12}, action_type, {2, 3, 0x11});
                bind.append_coded(act_spec, pair_type);
                if (bind.matches(27, spec, 0, act_spec) &&
                    bind.matches(10, row, 2, at(Id::SpanActionCtor).contract.signature)) {
                    step.target = Id::SpanActionCtor;
                }
            } else if (member == "Invoke" &&
                       bind.matches(27, spec, 0, bind.typed({0x15, 0x12}, action_type, {2, 3, 0x1e, 0})) &&
                       bind.matches(10, row, 2, at(Id::SpanActionInvoke).contract.signature)) {
                step.target = Id::SpanActionInvoke;
            }
        } else if (token >> 24 == 43) {
            const auto check_spec = [&](Id target, const BytesVec& sig, uint8_t elem = 0) {
                const auto mtok = at(target).function.method->token;
                if (t.get(43, row, 0) == ((mtok & mask) << 1) && bind.matches(43, row, 1, sig)) {
                    step.target = target;
                    step.elem_tag = elem;
                }
            };
            check_spec(Id::ArrayEmpty, {10, 1, 5}, 5);
            check_spec(Id::GcAllocUninit, {10, 1, 5}, 5);
            check_spec(Id::RangeThrowIfNegative, {10, 1, 8});
            check_spec(Id::RangeThrowIfGreater, {10, 1, 8});
            check_spec(Id::RangeThrowNegative, {10, 1, 0x1e, 0});
            check_spec(Id::RangeThrowGreater, {10, 1, 0x1e, 0});
            check_spec(Id::TypeHandleOf, {10, 1, 14});
            check_spec(Id::ContainsRefs, {10, 1, 0x13, 0});
            check_spec(Id::UnsafeAdd, {10, 1, 0x13, 0});
            check_spec(Id::ArrayDataRef, {10, 1, 0x13, 0});
            check_spec(Id::StringCreate, bind.typed({10, 1, 0x11}, pair_type));
        }

        require(step.target != Id::Count, "unsupported convert hex call target");
        const bool is_ctor = step.target == Id::ClosureCtor || step.target == Id::ObjectCtor ||
                             step.target == Id::RuntimeHandleCtor || step.target == Id::TypeHandleCtor ||
                             step.target == Id::ValueTupleCtor ||
                             (step.target >= Id::RosCtorArray && step.target <= Id::RosCtorRefLen) ||
                             step.target == Id::SpanCtorArray || step.target == Id::SpanCtorRefLen ||
                             step.target == Id::SpanActionCtor ||
                             (step.target >= Id::FormatCtor && step.target <= Id::RangeParamCtor);
        const bool is_callvirt = step.target == Id::StringRawData || step.target == Id::StringLength ||
                                 step.target == Id::RuntimeGetHandle || step.target == Id::RuntimeIsValueTypeImpl ||
                                 step.target == Id::SpanActionInvoke;
        const bool base_ctor = step.target == Id::ObjectCtor;
        const uint32_t expected_op = base_ctor ? 0x28u : is_ctor ? 0x73u : is_callvirt ? 0x6fu : 0x28u;
        require(ins.op == expected_op, "wrong convert hex call opcode");
        require(edge_permitted(caller, step.target), "disallowed convert hex call edge");
        return step;
    }

    static bool edge_permitted(Id caller, Id target) {
        switch (caller) {
        case Id::ToHexArray:
            return target == Id::NullThrowIfNull || target == Id::RosCtorArray || target == Id::ToHexSpan;
        case Id::ToHexArrayRange:
            return target == Id::NullThrowIfNull || target == Id::RangeThrowIfNegative ||
                   target == Id::RangeThrowIfGreater || target == Id::RosCtorArrayRange || target == Id::ToHexSpan;
        case Id::ToHexSpan:
            return target == Id::RosGetLength || target == Id::RangeThrowIfGreater || target == Id::HexToString;
        case Id::ToHexLowerArray:
            return target == Id::NullThrowIfNull || target == Id::RosCtorArray || target == Id::ToHexLowerSpan;
        case Id::ToHexLowerArrayRange:
            return target == Id::NullThrowIfNull || target == Id::RangeThrowIfNegative ||
                   target == Id::RangeThrowIfGreater || target == Id::RosCtorArrayRange || target == Id::ToHexLowerSpan;
        case Id::ToHexLowerSpan:
            return target == Id::RosGetLength || target == Id::RangeThrowIfGreater || target == Id::HexToString;
        case Id::TryToHexChars: case Id::TryToHexLowerChars:
            return target == Id::RosGetLength || target == Id::SpanGetLength || target == Id::EncodeUtf16;
        case Id::TryToHexBytes: case Id::TryToHexLowerBytes:
            return target == Id::RosGetLength || target == Id::SpanGetLength || target == Id::EncodeUtf8;
        case Id::FromHexString:
            return target == Id::ThrowHelperNullArg || target == Id::AsSpanString || target == Id::FromHexCharSpan;
        case Id::FromHexCharSpan:
            return target == Id::RosGetLength || target == Id::ArrayEmpty || target == Id::IntIsEven ||
                   target == Id::ThrowHelperBadHexLen || target == Id::GcAllocUninit ||
                   target == Id::SpanOpImplicit || target == Id::TryDecodeUtf16 ||
                   target == Id::ThrowHelperBadHexChar;
        case Id::FromHexByteSpan:
            return target == Id::RosGetLength || target == Id::ArrayEmpty || target == Id::IntIsEven ||
                   target == Id::ThrowHelperBadHexLen || target == Id::GcAllocUninit ||
                   target == Id::SpanOpImplicit || target == Id::TryDecodeUtf8 ||
                   target == Id::ThrowHelperBadHexChar;
        case Id::FromHexStatusString:
            return target == Id::NullThrowIfNull || target == Id::AsSpanString || target == Id::FromHexStatusCharSpan;
        case Id::FromHexStatusCharSpan:
            return target == Id::RosGetLength || target == Id::MathDivRem || target == Id::SpanGetLength ||
                   target == Id::RosSlice || target == Id::SpanSlice || target == Id::TryDecodeUtf16;
        case Id::FromHexStatusByteSpan:
            return target == Id::RosGetLength || target == Id::MathDivRem || target == Id::SpanGetLength ||
                   target == Id::RosSlice || target == Id::SpanSlice || target == Id::TryDecodeUtf8;
        case Id::HexToString:
            return target == Id::PairSetBytes || target == Id::PairSetCasing || target == Id::RosGetLength ||
                   target == Id::SpanActionCtor || target == Id::StringCreate;
        case Id::ClosureCctor: return target == Id::ClosureCtor;
        case Id::ClosureCtor: return target == Id::ObjectCtor;
        case Id::ClosureLambda:
            return target == Id::PairGetBytes || target == Id::PairGetCasing || target == Id::EncodeUtf16;
        case Id::EncodeUtf16:
            return target == Id::Ssse3Supported || target == Id::RosGetItem ||
                   target == Id::ToCharsBuffer || target == Id::RosGetLength;
        case Id::EncodeUtf8:
            return target == Id::Ssse3Supported || target == Id::RosGetItem ||
                   target == Id::ToBytesBuffer || target == Id::RosGetLength;
        case Id::ToCharsBuffer: case Id::ToBytesBuffer: return target == Id::SpanGetItem;
        case Id::TryDecodeUtf16: return target == Id::Ssse3Supported || target == Id::TryDecodeUtf16Scalar;
        case Id::TryDecodeUtf8: return target == Id::Ssse3Supported || target == Id::TryDecodeUtf8Scalar;
        case Id::TryDecodeUtf16Scalar: case Id::TryDecodeUtf8Scalar:
            return target == Id::RosGetItem || target == Id::FromChar ||
                   target == Id::SpanGetItem || target == Id::SpanGetLength;
        case Id::FromChar:
            return target == Id::CharToHexLookup || target == Id::RosGetLength || target == Id::RosGetItem;
        case Id::CharToHexLookup: return target == Id::RosCtorPtrLen;
        case Id::StringCreate:
            return target == Id::ThrowHelperNullArg || target == Id::ThrowHelperRangeArg ||
                   target == Id::StringFastAlloc || target == Id::StringRawData ||
                   target == Id::SpanCtorRefLen || target == Id::SpanActionInvoke;
        case Id::StringFastAlloc:
            return target == Id::TypeHandleOf || target == Id::TypeHandleAsMT ||
                   target == Id::StringFastAllocService;
        case Id::TypeHandleOf:
            return target == Id::TypeFromHandle || target == Id::RuntimeGetHandle ||
                   target == Id::RuntimeHandleToIntPtr || target == Id::TypeHandleCtor;
        case Id::RuntimeGetHandle: return target == Id::RuntimeHandleCtor;
        case Id::RuntimeHandleToIntPtr: return target == Id::RuntimeHandleGetValue;
        case Id::TypeGetIsValueType: return target == Id::RuntimeIsValueTypeImpl;
        case Id::RuntimeIsValueTypeImpl:
            return target == Id::RuntimeGetNativeTH || target == Id::TypeHandleIsTypeDesc ||
                   target == Id::TypeHandleAsMT || target == Id::MTGetIsValueType || target == Id::GcKeepAlive;
        case Id::RuntimeGetNativeTH: return target == Id::TypeHandleCtor;
        case Id::AsSpanString:
            return target == Id::StringRawData || target == Id::StringLength || target == Id::RosCtorRefLen;
        case Id::MathDivRem: return target == Id::ValueTupleCtor;
        case Id::RosCtorArray: return target == Id::ArrayDataRef;
        case Id::RosCtorArrayRange:
            return target == Id::ThrowRangeVoid || target == Id::ArrayDataRef || target == Id::UnsafeAdd;
        case Id::RosCtorPtrLen: return target == Id::ContainsRefs || target == Id::ThrowRangeVoid;
        case Id::RosGetItem: case Id::SpanGetItem:
            return target == Id::ThrowIndexVoid || target == Id::UnsafeAdd;
        case Id::RosSlice:
            return target == Id::ThrowRangeVoid || target == Id::UnsafeAdd || target == Id::RosCtorRefLen;
        case Id::SpanOpImplicit: return target == Id::SpanCtorArray;
        case Id::SpanCtorArray:
            return target == Id::TypeFromHandle || target == Id::TypeGetIsValueType || target == Id::ArrayDataRef;
        case Id::SpanSlice:
            return target == Id::ThrowRangeVoid || target == Id::UnsafeAdd || target == Id::SpanCtorRefLen;
        case Id::NullThrowIfNull: return target == Id::NullThrow;
        case Id::NullThrow: return target == Id::NullCtor;
        case Id::ThrowHelperNullArg: return target == Id::ThrowHelperGetArgName || target == Id::NullCtor;
        case Id::ThrowHelperRangeArg: return target == Id::ThrowHelperGetArgName || target == Id::RangeParamCtor;
        case Id::ThrowHelperBadHexLen: return target == Id::SrBadHexLen || target == Id::FormatCtor;
        case Id::ThrowHelperBadHexChar: return target == Id::SrBadHexChar || target == Id::FormatCtor;
        case Id::SrBadHexLen: case Id::SrBadHexChar: case Id::SrMustBeNonNeg: case Id::SrMustBeLessEq:
            return target == Id::SrGetResource;
        case Id::RangeThrowIfNegative: return target == Id::IntIsNegative || target == Id::RangeThrowNegative;
        case Id::RangeThrowIfGreater: return target == Id::IntCompareTo || target == Id::RangeThrowGreater;
        case Id::RangeThrowNegative:
            return target == Id::SrMustBeNonNeg || target == Id::SrFormat2 || target == Id::RangeActualCtor;
        case Id::RangeThrowGreater:
            return target == Id::SrMustBeLessEq || target == Id::SrFormat3 || target == Id::RangeActualCtor;
        default: return false;
        }
    }

    FieldKind resolve_field(const Binding& bind, Id caller, const Instruction& ins) const {
        const auto token = ins.operand;
        const auto row = token & mask;
        const auto& t = bind.tables;
        if (token >> 24 == 4) {
            if (token == f_string_empty_ && ins.op == 0x7e) return FieldKind::StringEmpty;
            if (token == f_string_len_ && ins.op == 0x7b) return FieldKind::StringLength;
            if (token == f_string_first_ && ins.op == 0x7c) return FieldKind::StringFirst;
            if (token == f_little_endian_ && ins.op == 0x7e) return FieldKind::BitConverterLittleEndian;
            if (token == hex_table_.field && ins.op == 0x7f && caller == Id::CharToHexLookup) return FieldKind::LookupRva;
            if (token == f_pair_bytes_ && (ins.op == 0x7b || ins.op == 0x7d)) return FieldKind::PairBytes;
            if (token == f_pair_casing_ && (ins.op == 0x7b || ins.op == 0x7d)) return FieldKind::PairCasing;
            if (token == f_closure_9_ && (ins.op == 0x7e || ins.op == 0x80)) return FieldKind::ClosureInstance;
            if (token == f_closure_action_ && (ins.op == 0x7e || ins.op == 0x80)) return FieldKind::ClosureAction;
            if (token == f_handle_type_ && (ins.op == 0x7b || ins.op == 0x7d)) return FieldKind::RuntimeType;
            if (token == f_th_addr_ && (ins.op == 0x7b || ins.op == 0x7d)) return FieldKind::TypeAddress;
            if (token == f_rt_handle_ && ins.op == 0x7b) return FieldKind::RuntimeAddress;
            if (token == f_mt_flags_ && ins.op == 0x7b) return FieldKind::MethodTableFlags;
            require(false, "invalid convert hex FieldDef");
        }
        require(token >> 24 == 10 && row && row <= t.count(10), "invalid convert hex field reference");
        const auto member = t.string(t.get(10, row, 1));
        const auto parent = t.get(10, row, 0);
        require((parent & 7u) == 4, "expected TypeSpec field owner");
        const auto spec = parent >> 3;
        if (bind.matches(27, spec, 0, bind.span_sig(ros_type, 0x13))) {
            if (member == "_reference" && bind.matches(10, row, 2, {6, 0x10, 0x13, 0})) return FieldKind::RosRef;
            if (member == "_length" && bind.matches(10, row, 2, {6, 8})) return FieldKind::RosLen;
        } else if (bind.matches(27, spec, 0, bind.span_sig(span_type_name, 0x13))) {
            if (member == "_reference" && bind.matches(10, row, 2, {6, 0x10, 0x13, 0})) return FieldKind::SpanRef;
            if (member == "_length" && bind.matches(10, row, 2, {6, 8})) return FieldKind::SpanLen;
        } else if (bind.matches(27, spec, 0, bind.typed({0x15, 0x11}, tuple_type, {2, 8, 8})) ||
                   bind.matches(27, spec, 0, bind.typed({0x15, 0x11}, tuple_type, {2, 0x13, 0, 0x13, 1}))) {
            if (member == "Item1" && bind.matches(10, row, 2, {6, 0x13, 0})) return FieldKind::TupleItem1;
            if (member == "Item2" && bind.matches(10, row, 2, {6, 0x13, 1})) return FieldKind::TupleItem2;
        }
        require(false, "unsupported convert hex field MemberRef");
        return FieldKind::None;
    }

    void validate_all(const Binding& bind) {
        mark_dead_regions(bind);
        const metadata::UserStringHeap user_strings(bind.core.pe);
        const auto& t = bind.tables;
        const auto lambda_tok = at(Id::ClosureLambda).function.method->token;
        for (size_t i = 0; i < static_cast<size_t>(Id::ArrayEmpty); ++i) {
            auto& node = nodes_.at(i);
            const auto id = static_cast<Id>(i);
            node.steps.resize(node.function.code.size());
            for (size_t pc = 0; pc < node.function.code.size(); ++pc) {
                if (pc >= node.dead_begin && pc < node.dead_end) continue;
                const auto& ins = node.function.code[pc];
                auto& step = node.steps[pc];
                step.token = ins.operand;
                if (ins.op == 0x28 || ins.op == 0x6f || ins.op == 0x73) {
                    step = resolve_call(bind, id, ins);
                } else if (ins.op == 0x72) {
                    step.literal = user_strings.read(ins.operand, node.function.method->il_offset + ins.il + 1, 256);
                    bytes += step.literal.size() * sizeof(char16_t);
                } else if (ins.op == 0x7b || ins.op == 0x7c || ins.op == 0x7d ||
                           ins.op == 0x7e || ins.op == 0x7f || ins.op == 0x80) {
                    step.field = resolve_field(bind, id, ins);
                } else if (ins.op == 0x8c) {
                    require((id == Id::RangeThrowNegative || id == Id::RangeThrowGreater) &&
                            ins.operand >> 24 == 27 && bind.matches(27, ins.operand & mask, 0, {0x1e, 0}),
                            "invalid convert hex box");
                } else if (ins.op == 0xd0) {
                    const bool ok =
                        (id == Id::TypeHandleOf && ins.operand >> 24 == 27 &&
                         bind.matches(27, ins.operand & mask, 0, {0x1e, 0})) ||
                        (id == Id::SpanCtorArray && ins.operand >> 24 == 27 &&
                         bind.matches(27, ins.operand & mask, 0, {0x13, 0}));
                    require(ok, "invalid convert hex ldtoken");
                } else if (ins.op == 0xfe06) {
                    require(id == Id::HexToString && ins.operand == lambda_tok, "invalid convert hex ldftn");
                } else if (ins.op == 0xfe15) {
                    const bool ok =
                        (id == Id::HexToString && ins.operand == bind.owner(pair_type)) ||
                        (id == Id::AsSpanString && ins.operand >> 24 == 27 &&
                         bind.matches(27, ins.operand & mask, 0, bind.span_sig(ros_type, 3))) ||
                        ((id == Id::RosCtorArray || id == Id::RosCtorArrayRange) && ins.operand >> 24 == 27 &&
                         bind.matches(27, ins.operand & mask, 0, bind.span_sig(ros_type, 0x13))) ||
                        (id == Id::SpanCtorArray && ins.operand >> 24 == 27 &&
                         bind.matches(27, ins.operand & mask, 0, bind.span_sig(span_type_name, 0x13)));
                    require(ok, "invalid convert hex initobj");
                }
            }
            verify_body(id);
            (void)t;
        }
    }

    void verify_body(Id id) const {
        const auto& node = at(id);
        const auto& fn = node.function;
        const auto& m = *fn.method;
        const auto& c = node.contract;
        const auto& code = fn.code;
        std::vector<VerifyState> incoming(code.size());
        std::vector<size_t> work;
        incoming[0].reached = true;
        work.push_back(0);

        const auto backedge_ok = [&](size_t pc, size_t target, uint32_t op) {
            if (target > pc) return true;
            return op == 0x32 &&
                   (id == Id::EncodeUtf16 || id == Id::EncodeUtf8 ||
                    id == Id::TryDecodeUtf16Scalar || id == Id::TryDecodeUtf8Scalar);
        };

        while (!work.empty()) {
            const auto pc = work.back();
            work.pop_back();
            require(pc < code.size() && !(pc >= node.dead_begin && pc < node.dead_end),
                    "branch enters pruned hardware or non-primitive region");
            auto st = incoming[pc];
            const auto& ins = code[pc];
            const auto& step = node.steps[pc];
            const auto op = ins.op;
            const auto arg = ins.operand;

            const auto push = [&](K k) {
                require(st.size < m.max_stack && k != K::Void, "convert hex verify stack overflow");
                st.stack[st.size++] = k;
            };
            const auto pop = [&](K expected) -> K {
                require(st.size > 0, "convert hex verify stack underflow");
                const auto actual = st.stack[--st.size];
                require(slot_compat(actual, expected), "convert hex verify operand type mismatch");
                return actual;
            };
            const auto pop_any = [&]() -> K {
                require(st.size > 0, "convert hex verify stack underflow");
                return st.stack[--st.size];
            };
            const auto enqueue = [&](size_t target) {
                require(target < code.size() && !(target >= node.dead_begin && target < node.dead_end),
                        "convert hex branch into pruned region");
                auto& dst = incoming[target];
                if (!dst.reached) {
                    dst = st;
                    dst.reached = true;
                    work.push_back(target);
                    return;
                }
                require(dst.size == st.size, "convert hex stack height mismatch at join");
                for (size_t i = 0; i < st.size; ++i)
                    require(slot_compat(st.stack[i], dst.stack[i]), "convert hex stack type mismatch at join");
                const auto merged_assigned = dst.assigned & st.assigned;
                const auto merged_init = dst.initialized & st.initialized;
                if (merged_assigned != dst.assigned || merged_init != dst.initialized) {
                    dst.assigned = merged_assigned;
                    dst.initialized = merged_init;
                    work.push_back(target);
                }
            };

            bool fallthrough = true;
            if ((op >= 2 && op <= 5) || op == 0x0e) {
                require(arg < c.parameters.size(), "arg out of range");
                push(c.parameters[arg]);
            } else if (op == 0x10) {
                require(arg < c.parameters.size(), "starg out of range");
                pop(c.parameters[arg]);
            } else if (op == 0x0f) {
                require(arg < c.parameters.size(), "ldarga out of range");
                const auto pk = c.parameters[arg];
                if (pk == K::RosByte) push(K::RosByteRef);
                else if (pk == K::RosChar) push(K::RosCharRef);
                else if (pk == K::SpanByte) push(K::SpanByteRef);
                else if (pk == K::SpanChar) push(K::SpanCharRef);
                else if (pk == K::Pair) push(K::PairRef);
                else if (pk == K::RuntimeHandle) push(K::RuntimeHandleRef);
                else if (pk == K::Int) push(K::IntRef);
                else require(false, "unsupported ldarga kind");
            } else if ((op >= 6 && op <= 9) || op == 0x11) {
                require(arg < c.types.size(), "ldloc out of range");
                require(m.init_locals || (st.assigned & (1u << arg)), "uninitialized local read");
                push(c.types[arg]);
            } else if ((op >= 10 && op <= 13) || op == 0x13) {
                require(arg < c.types.size(), "stloc out of range");
                pop(c.types[arg]);
                st.assigned |= 1u << arg;
            } else if (op == 0x12) {
                require(arg < c.types.size(), "ldloca out of range");
                const auto lk = c.types[arg];
                if (lk == K::Pair) push(K::PairRef);
                else if (lk == K::RosByte) push(K::RosByteRef);
                else if (lk == K::RosChar) push(K::RosCharRef);
                else if (lk == K::Int) push(K::IntRef);
                else if (lk == K::TypeHandle) push(K::TypeHandleRef);
                else require(false, "unsupported ldloca kind");
            } else if (op == 0xfe15) {
                const auto rk = pop_any();
                require(rk == K::PairRef || rk == K::RosByteRef || rk == K::RosCharRef ||
                        rk == K::RosAnyRef || rk == K::SpanAnyRef, "invalid initobj receiver");
                if (id == Id::HexToString && pc > 0 && code[pc - 1].op == 0x12)
                    st.assigned |= 1u << code[pc - 1].operand;
                if (id == Id::AsSpanString && pc > 0 && code[pc - 1].op == 0x12)
                    st.assigned |= 1u << code[pc - 1].operand;
                if (id == Id::RosCtorArray || id == Id::RosCtorArrayRange || id == Id::SpanCtorArray)
                    st.initialized = 3;
            } else if (op == 0x14) {
                push(K::Text);
            } else if (op >= 0x15 && op <= 0x20) {
                push(K::Int);
            } else if (op == 0x72) {
                push(K::Text);
            } else if (op == 0x25) {
                require(st.size > 0, "dup on empty stack");
                push(st.stack[st.size - 1]);
            } else if (op == 0x26) {
                pop_any();
            } else if (op == 0xd0) {
                push(K::RuntimeHandle);
            } else if (op == 0xfe06) {
                push(K::FuncPtr);
            } else if (op == 0x8c) {
                pop(K::Int);
                push(K::BoxInt);
            } else if (op == 0x8e) {
                pop(K::ByteArray);
                push(K::Native);
            } else if (op == 0x69) {
                const auto k = pop_any();
                require(k == K::Native || k == K::Int, "invalid conv.i4");
                push(K::Int);
            } else if (op == 0x6e) {
                pop(K::Int);
                push(K::Wide);
            } else if (op == 0xd1 || op == 0xd2) {
                pop(K::Int);
                push(K::Int);
            } else if (op == 0xd3 || op == 0xe0) {
                const auto k = pop_any();
                require(k == K::Int || k == K::Native, "invalid conv.i/conv.u");
                if (id == Id::RuntimeHandleGetValue) push(K::TypeAddress);
                else push(K::Native);
            } else if (op == 0x65) {
                pop(K::Int);
                push(K::Int);
            } else if (op == 0x58 || op == 0x59 || op == 0x5a || op == 0x5b ||
                       op == 0x5f || op == 0x60 || op == 0x62 || op == 0x64) {
                const auto rhs = pop_any();
                const auto lhs = pop_any();
                if (op == 0x58 && lhs == K::Wide && rhs == K::Wide) push(K::Wide);
                else if (op == 0x5f && lhs == K::TypeAddress && rhs == K::Native) push(K::Native);
                else {
                    require(lhs == K::Int && rhs == K::Int, "invalid binary arithmetic operands");
                    push(K::Int);
                }
            } else if (op == 0xfe01 || op == 0xfe02 || op == 0xfe03 || op == 0xfe04) {
                const auto rhs = pop_any();
                const auto lhs = pop_any();
                require((lhs == K::Int && rhs == K::Int) ||
                        (op == 0xfe03 && lhs == K::Native && rhs == K::Native),
                        "invalid comparison operands");
                push(K::Int);
            } else if (op == 0x47) {
                pop(K::ByteRef);
                push(K::Int);
            } else if (op == 0x49) {
                pop(K::CharRef);
                push(K::Int);
            } else if (op == 0x4a) {
                pop(K::IntRef);
                push(K::Int);
            } else if (op == 0x52) {
                pop(K::Int);
                pop(K::ByteRef);
            } else if (op == 0x53) {
                pop(K::Int);
                pop(K::CharRef);
            } else if (op == 0x54) {
                pop(K::Int);
                pop(K::IntRef);
            } else if (op == 0x7e) {
                switch (step.field) {
                case FieldKind::StringEmpty: push(K::Text); break;
                case FieldKind::BitConverterLittleEndian: push(K::Int); break;
                case FieldKind::ClosureInstance: push(K::ClosureObj); break;
                case FieldKind::ClosureAction: push(K::SpanAction); break;
                default: require(false, "invalid ldsfld");
                }
            } else if (op == 0x7f) {
                require(step.field == FieldKind::LookupRva, "invalid ldsflda");
                push(K::FieldPtr);
            } else if (op == 0x80) {
                if (step.field == FieldKind::ClosureInstance) pop(K::ClosureObj);
                else if (step.field == FieldKind::ClosureAction) pop(K::SpanAction);
                else require(false, "invalid stsfld");
            } else if (op == 0x7c) {
                require(step.field == FieldKind::StringFirst, "invalid ldflda");
                pop(K::Text);
                push(K::CharRef);
            } else if (op == 0x7b) {
                switch (step.field) {
                case FieldKind::StringLength: pop(K::Text); push(K::Int); break;
                case FieldKind::PairBytes: pop(K::PairRef); push(K::RosByte); break;
                case FieldKind::PairCasing: pop(K::PairRef); push(K::Int); break;
                case FieldKind::TupleItem1: case FieldKind::TupleItem2: pop(K::Tuple); push(K::Int); break;
                case FieldKind::RosRef: pop(K::RosAnyRef); push(K::ElemRef); break;
                case FieldKind::RosLen: pop(K::RosAnyRef); push(K::Int); break;
                case FieldKind::SpanRef: pop(K::SpanAnyRef); push(K::ElemRef); break;
                case FieldKind::SpanLen: pop(K::SpanAnyRef); push(K::Int); break;
                case FieldKind::RuntimeType: pop(K::RuntimeHandleRef); push(K::StringType); break;
                case FieldKind::TypeAddress: pop(K::TypeHandleRef); push(K::TypeAddress); break;
                case FieldKind::RuntimeAddress: pop(K::StringType); push(K::TypeAddress); break;
                case FieldKind::MethodTableFlags: pop(K::TypeAddress); push(K::Int); break;
                default: require(false, "invalid ldfld");
                }
            } else if (op == 0x7d) {
                switch (step.field) {
                case FieldKind::PairBytes: pop(K::RosByte); pop(K::PairRef); break;
                case FieldKind::PairCasing: pop(K::Int); pop(K::PairRef); break;
                case FieldKind::TupleItem1: case FieldKind::TupleItem2:
                    pop(K::Int); pop(K::TupleRef);
                    st.initialized |= step.field == FieldKind::TupleItem1 ? 1u : 2u;
                    break;
                case FieldKind::RosRef:
                    if (id == Id::RosCtorPtrLen) pop(K::FieldPtr);
                    else pop(K::ElemRef);
                    pop(K::RosAnyRef);
                    st.initialized |= 1u;
                    break;
                case FieldKind::RosLen:
                    pop(K::Int); pop(K::RosAnyRef);
                    st.initialized |= 2u;
                    break;
                case FieldKind::SpanRef:
                    pop(K::ElemRef); pop(K::SpanAnyRef);
                    st.initialized |= 1u;
                    break;
                case FieldKind::SpanLen:
                    pop(K::Int); pop(K::SpanAnyRef);
                    st.initialized |= 2u;
                    break;
                case FieldKind::RuntimeType:
                    pop(K::StringType); pop(K::RuntimeHandleRef);
                    st.initialized = 3;
                    break;
                case FieldKind::TypeAddress:
                    pop(K::TypeAddress); pop(K::TypeHandleRef);
                    st.initialized = 3;
                    break;
                default: require(false, "invalid stfld");
                }
            } else if (op == 0x28 || op == 0x6f || op == 0x73) {
                const auto& child = at(step.target).contract;
                const bool ctor_value = step.target == Id::RuntimeHandleCtor || step.target == Id::TypeHandleCtor ||
                                        step.target == Id::ValueTupleCtor || step.target == Id::ClosureCtor ||
                                        (step.target >= Id::RosCtorArray && step.target <= Id::RosCtorRefLen) ||
                                        step.target == Id::SpanCtorArray || step.target == Id::SpanCtorRefLen;
                const size_t first_param = ctor_value ? 1u : 0u;
                for (size_t k = child.parameters.size(); k > first_param; --k) {
                    K expected = child.parameters[k - 1];
                    if (step.target == Id::NullThrowIfNull && k == 1 &&
                        (id == Id::FromHexStatusString)) expected = K::Text;
                    if (expected == K::RosAnyRef)
                        expected = step.elem_tag == 5 ? K::RosByteRef : step.elem_tag == 3 ? K::RosCharRef : K::RosAnyRef;
                    else if (expected == K::SpanAnyRef)
                        expected = step.elem_tag == 5 ? K::SpanByteRef : step.elem_tag == 3 ? K::SpanCharRef : K::SpanAnyRef;
                    else if (expected == K::RosAny)
                        expected = step.elem_tag == 5 ? K::RosByte : step.elem_tag == 3 ? K::RosChar : K::RosAny;
                    else if (expected == K::SpanAny)
                        expected = step.elem_tag == 5 ? K::SpanByte : step.elem_tag == 3 ? K::SpanChar : K::SpanAny;
                    else if (expected == K::ElemRef)
                        expected = step.elem_tag == 5 ? K::ByteRef : step.elem_tag == 3 ? K::CharRef : K::ElemRef;
                    pop(expected);
                }
                K res = child.result;
                if (ctor_value) {
                    if (step.target == Id::RuntimeHandleCtor) res = K::RuntimeHandle;
                    else if (step.target == Id::TypeHandleCtor) res = K::TypeHandle;
                    else if (step.target == Id::ValueTupleCtor) res = K::Tuple;
                    else if (step.target == Id::ClosureCtor) res = K::ClosureObj;
                    else if (step.target >= Id::RosCtorArray && step.target <= Id::RosCtorRefLen)
                        res = step.elem_tag == 5 ? K::RosByte : step.elem_tag == 3 ? K::RosChar : K::RosAny;
                    else
                        res = step.elem_tag == 5 ? K::SpanByte : step.elem_tag == 3 ? K::SpanChar : K::SpanAny;
                } else if (res == K::RosAny) {
                    res = step.elem_tag == 5 ? K::RosByte : step.elem_tag == 3 ? K::RosChar : K::RosAny;
                } else if (res == K::SpanAny) {
                    res = step.elem_tag == 5 ? K::SpanByte : step.elem_tag == 3 ? K::SpanChar : K::SpanAny;
                } else if (res == K::ElemRef) {
                    res = step.elem_tag == 5 ? K::ByteRef : step.elem_tag == 3 ? K::CharRef : K::ElemRef;
                }
                if (res != K::Void) push(res);
            } else if (op == 0x2b || op == 0x38) {
                require(backedge_ok(pc, ins.target, op), "unexpected unconditional backedge");
                enqueue(ins.target);
                fallthrough = false;
            } else if (op == 0x2c || op == 0x2d || op == 0x39 || op == 0x3a) {
                const auto cond = pop_any();
                require(cond == K::Int || cond == K::Text || cond == K::ByteArray ||
                        cond == K::SpanAction || cond == K::StringType,
                        "invalid unary branch operand");
                // Constant pruned guard checks:
                const bool pruned_take =
                    ((id == Id::EncodeUtf16 || id == Id::EncodeUtf8) && pc == 3) ||
                    ((id == Id::TryDecodeUtf16 || id == Id::TryDecodeUtf8) && pc == 7) ||
                    (id == Id::RuntimeIsValueTypeImpl && pc == 5) ||
                    (id == Id::RosCtorPtrLen && pc == 1) ||
                    (id == Id::SpanCtorArray && pc == 8);
                const bool pruned_skip =
                    (id == Id::TryDecodeUtf16 || id == Id::TryDecodeUtf8) && pc == 3;
                if (pruned_take) {
                    enqueue(ins.target);
                    fallthrough = false;
                } else if (pruned_skip) {
                    // Never jump to SIMD block; fall through to pc + 1 only.
                } else {
                    require(backedge_ok(pc, ins.target, op), "unexpected conditional backedge");
                    enqueue(ins.target);
                }
            } else if ((op >= 0x2e && op <= 0x37) || (op >= 0x3b && op <= 0x44)) {
                const auto rhs = pop_any();
                const auto lhs = pop_any();
                require((lhs == K::Int && rhs == K::Int) ||
                        ((op == 0x36 || op == 0x43) && lhs == K::Wide && rhs == K::Wide),
                        "invalid binary branch operands");
                require(backedge_ok(pc, ins.target, op), "unexpected binary backedge");
                enqueue(ins.target);
            } else if (op == 0x45) {
                require(id == Id::ThrowHelperGetArgName, "unexpected switch");
                pop(K::Int);
                for (const auto target : ins.targets) {
                    require(target > pc && target < code.size(), "invalid switch target");
                    enqueue(target);
                }
            } else if (op == 0x2a) {
                if (c.result != K::Void) pop(c.result);
                if (id == Id::RosCtorArray || id == Id::RosCtorArrayRange || id == Id::RosCtorPtrLen ||
                    id == Id::RosCtorRefLen || id == Id::SpanCtorArray || id == Id::SpanCtorRefLen ||
                    id == Id::ValueTupleCtor || id == Id::RuntimeHandleCtor || id == Id::TypeHandleCtor) {
                    require(st.initialized == 3, "uninitialized value constructor return");
                }
                require(st.size == 0, "non-empty stack at ret");
                fallthrough = false;
            } else if (op == 0x7a) {
                const auto err = pop_any();
                require(err == K::FormatError || err == K::NullError || err == K::RangeError,
                        "invalid throw operand");
                require(st.size == 0, "non-empty stack at throw");
                fallthrough = false;
            } else {
                require(false, "unsupported convert hex opcode");
            }
            if (fallthrough) enqueue(pc + 1);
        }

        // Every instruction outside the proven dead region must be reached.
        for (size_t pc = 0; pc < code.size(); ++pc) {
            if (pc >= node.dead_begin && pc < node.dead_end) {
                require(!incoming[pc].reached, "pruned hardware region became reachable");
            } else {
                require(incoming[pc].reached, "unreachable instruction in convert hex body");
            }
        }
    }

    Cell invoke_call(const Method& caller, const Instruction& ins, Id target, uint8_t closed_elem,
                     Args args, RuntimeContext& ctx, uint32_t depth) const {
        const auto& callee_node = at(target);
        const auto& callee = *callee_node.function.method;
        if (ctx.host.trace) ctx.host.trace(caller, ins, callee, nullptr);

        // Managed frames (including delegated ArrayEmpty & GcAllocUninit)
        if (target < Id::FirstService) {
            if (depth <= 1 || !ctx.host.budget)
                throw ir::Error{7, caller.token, ins.il, "convert hex depth or fuel limit", &core_->image};
            if (ctx.host.trace) ctx.host.trace(caller, ins, callee, "enter");
            Cell result{};
            try {
                if (target == Id::ArrayEmpty) {
                    const auto id = ctx.host.array_empty(*array_empty_);
                    result = {K::ByteArray, id};
                } else if (target == Id::GcAllocUninit) {
                    LinkedStreamArray::Trace* captured_ptr = nullptr;
                    LinkedStreamArray::Trace captured;
                    if (ctx.host.trace) captured_ptr = &captured;
                    const auto id = gc_alloc_->run(
                        args[0].id, ctx.host.allocate_bytes, ctx.host.budget, depth - 1, captured_ptr);
                    if (ctx.host.trace && captured_ptr) {
                        for (size_t i = 0; i < captured.used; ++i) {
                            const auto& ev = captured.at(i);
                            ctx.host.trace(*ev.caller, *ev.site, *ev.callee, ev.event);
                        }
                    }
                    result = {K::ByteArray, id};
                } else {
                    result = execute_body(target, args, ctx, depth - 1, closed_elem);
                }
            } catch (...) {
                if (ctx.host.trace) ctx.host.trace(caller, ins, callee, "unwind");
                throw;
            }
            if (ctx.host.trace) ctx.host.trace(caller, ins, callee, "return");
            return result;
        }

        // Service boundaries
        if (ctx.host.trace) ctx.host.trace(caller, ins, callee, "service");
        switch (target) {
        case Id::StringFastAllocService:
            if (args[0].id != string_type_tok)
                throw ir::Error{3, caller.token, ins.il, "invalid string allocator method table", &core_->image};
            ctx.pending.allocate(ctx.host.strings, args[1].id);
            return {K::Text, 1, 0, 0, true};
        case Id::Ssse3Supported:
            return {K::Int, 0};
        case Id::SpanActionCtor:
            if (args[1].id != at(Id::ClosureLambda).function.method->token)
                throw ir::Error{3, caller.token, ins.il, "invalid SpanAction target", &core_->image};
            return {K::SpanAction, args[0].id, args[1].id};
        case Id::SpanActionInvoke: {
            if (!args[0].id || args[0].high != at(Id::ClosureLambda).function.method->token)
                throw ir::Error{3, caller.token, ins.il, "invalid SpanAction invocation", &core_->image};
            const auto& lambda = *at(Id::ClosureLambda).function.method;
            if (depth <= 1 || !ctx.host.budget)
                throw ir::Error{7, caller.token, ins.il, "convert hex depth or fuel limit", &core_->image};
            if (ctx.host.trace) ctx.host.trace(caller, ins, lambda, "enter");
            try {
                Args lambda_args{};
                lambda_args[0] = {K::ClosureObj, args[0].id};
                lambda_args[1] = args[1];
                lambda_args[2] = args[2];
                (void)execute_body(Id::ClosureLambda, lambda_args, ctx, depth - 1);
            } catch (...) {
                if (ctx.host.trace) ctx.host.trace(caller, ins, lambda, "unwind");
                throw;
            }
            if (ctx.host.trace) ctx.host.trace(caller, ins, lambda, "return");
            return {};
        }
        case Id::ContainsRefs:
            return {K::Int, 0};  // Byte and Char are primitive value types.
        case Id::UnsafeAdd: {
            auto ref = args[0];
            const auto delta = args[1].id;
            if (delta > ref.span.length)
                throw ir::Error{3, caller.token, ins.il, "convert hex byref offset out of range", &core_->image};
            ref.span.offset += delta;
            ref.span.length -= delta;
            return ref;
        }
        case Id::ArrayDataRef: {
            const auto arr_id = args[0].id;
            const auto len = arr_id ? ctx.host.bytes.size(arr_id) : 0u;
            Cell ref{K::ByteRef, arr_id};
            ref.span = {SpanDomain::HeapByteArray, arr_id, 0, len, true, false, false};
            return ref;
        }
        case Id::SrGetResource:
            return {K::Text, ctx.host.resource(*core_, args[0].id)};
        case Id::SrFormat2: case Id::SrFormat3: {
            auto& strings = ctx.host.strings;
            const auto& pat = strings.text(args[0].id);
            const auto& label = strings.text(args[1].id);
            const auto msg = target == Id::SrFormat2
                ? linked_format(pat, label, 8, args[2].id, nullptr)
                : linked_format(pat, 8, args[2].id, 8, args[3].id, nullptr, &label);
            return {K::Text, strings.create(msg)};
        }
        case Id::FormatCtor:
            return {K::FormatError, 0, args[0].id};
        case Id::NullCtor:
            return {K::NullError, args[0].id, 0};
        case Id::RangeActualCtor:
            return {K::RangeError, args[0].id, args[2].id, args[1].id, true};
        case Id::RangeParamCtor:
            return {K::RangeError, args[0].id, 0, 0, false};
        case Id::ThrowRangeVoid:
            throw LinkedConvertHex::Failure{{6, caller.token, ins.il, range_exc, &core_->image}};
        case Id::ThrowIndexVoid:
            throw LinkedConvertHex::Failure{{6, caller.token, ins.il, "System.IndexOutOfRangeException", &core_->image}};
        default:
            throw ir::Error{3, caller.token, ins.il, "invalid convert hex service", &core_->image};
        }
    }

    uint8_t read_byte_elem(const SpanData& sp, RuntimeContext& ctx, const Method& m, uint32_t il) const {
        if (sp.length == 0)
            throw ir::Error{3, m.token, il, "convert hex byte read out of bounds", &core_->image};
        switch (sp.domain) {
        case SpanDomain::CallerByte: {
            const auto& view = sp.dest_view ? ctx.input.dest_bytes : ctx.input.source_bytes;
            if (!view.read || sp.offset >= view.length)
                throw ir::Error{3, m.token, il, "convert hex caller byte read out of bounds", &core_->image};
            return view.read(sp.offset);
        }
        case SpanDomain::HeapByteArray:
            return ctx.host.bytes.read(sp.owner, sp.offset);
        case SpanDomain::StaticTable:
            if (sp.offset >= ctx.hex_table.size())
                throw ir::Error{3, m.token, il, "convert hex table read out of bounds", &core_->image};
            return ctx.hex_table[sp.offset];
        default:
            throw ir::Error{3, m.token, il, "invalid convert hex byte read domain", &core_->image};
        }
    }

    void write_byte_elem(const SpanData& sp, uint8_t value, RuntimeContext& ctx, const Method& m, uint32_t il) const {
        if (!sp.writable || sp.length == 0)
            throw ir::Error{3, m.token, il, "convert hex byte write out of bounds", &core_->image};
        switch (sp.domain) {
        case SpanDomain::CallerByte: {
            const auto& view = sp.dest_view ? ctx.input.dest_bytes : ctx.input.source_bytes;
            if (!view.write || sp.offset >= view.length)
                throw ir::Error{3, m.token, il, "convert hex caller byte write out of bounds", &core_->image};
            view.write(sp.offset, value);
            return;
        }
        case SpanDomain::HeapByteArray:
            ctx.host.bytes.write(sp.owner, sp.offset, value);
            return;
        default:
            throw ir::Error{3, m.token, il, "invalid convert hex byte write domain", &core_->image};
        }
    }

    uint16_t read_char_elem(const SpanData& sp, RuntimeContext& ctx, const Method& m, uint32_t il) const {
        if (sp.length == 0)
            throw ir::Error{3, m.token, il, "convert hex char read out of bounds", &core_->image};
        switch (sp.domain) {
        case SpanDomain::StringChars: {
            const auto& str = ctx.host.strings.text(sp.owner);
            if (sp.offset >= str.size())
                throw ir::Error{3, m.token, il, "convert hex string read out of bounds", &core_->image};
            return static_cast<uint16_t>(str[sp.offset]);
        }
        case SpanDomain::CallerChar: {
            const auto& cv = sp.dest_view ? ctx.input.dest_chars : ctx.input.source_chars;
            if (sp.offset >= cv.length)
                throw ir::Error{3, m.token, il, "convert hex char span read out of bounds", &core_->image};
            return ctx.host.chars.read(cv.owner, cv.index + sp.offset, &ctx.host.strings);
        }
        default:
            throw ir::Error{3, m.token, il, "invalid convert hex char read domain", &core_->image};
        }
    }

    void write_char_elem(const SpanData& sp, uint16_t value, RuntimeContext& ctx, const Method& m, uint32_t il) const {
        if (!sp.writable || sp.length == 0)
            throw ir::Error{3, m.token, il, "convert hex char write out of bounds", &core_->image};
        switch (sp.domain) {
        case SpanDomain::PendingString:
            ctx.pending.write_char(sp.offset, static_cast<char16_t>(value));
            return;
        case SpanDomain::CallerChar: {
            const auto& cv = sp.dest_view ? ctx.input.dest_chars : ctx.input.source_chars;
            if (cv.read_only || sp.offset >= cv.length)
                throw ir::Error{3, m.token, il, "convert hex char span write out of bounds", &core_->image};
            ctx.host.chars.write(cv.owner, cv.index + sp.offset, value);
            return;
        }
        default:
            throw ir::Error{3, m.token, il, "invalid convert hex char write domain", &core_->image};
        }
    }

    uint32_t& closure_field(RuntimeContext& ctx, uint32_t field_tok) const {
        if (ctx.host.closure_slot) return ctx.host.closure_slot(closure_type_tok, field_tok);
        return ctx.local_closure[field_tok == f_closure_9_ ? 0u : 1u];
    }

    void ensure_closure_cctor(const Method& caller, const Instruction& ins, RuntimeContext& ctx, uint32_t depth) const {
        auto& instance_slot = closure_field(ctx, f_closure_9_);
        if (instance_slot) return;
        const auto& cctor = *at(Id::ClosureCctor).function.method;
        if (depth <= 1 || !ctx.host.budget)
            throw ir::Error{7, caller.token, ins.il, "convert hex cctor depth or fuel limit", &core_->image};
        if (ctx.host.trace_field) ctx.host.trace_field(caller, ins.il, ins.operand, cctor, "enter");
        try {
            Args empty{};
            (void)execute_body(Id::ClosureCctor, empty, ctx, depth - 1);
        } catch (...) {
            if (ctx.host.trace_field) ctx.host.trace_field(caller, ins.il, ins.operand, cctor, "unwind");
            throw;
        }
        if (ctx.host.trace_field) ctx.host.trace_field(caller, ins.il, ins.operand, cctor, "return");
    }

    const Module* core_ = nullptr;
    std::array<Body, static_cast<size_t>(Id::Count)> nodes_{};
    LinkedByteTable hex_table_{};
    std::unique_ptr<LinkedArrayEmpty> array_empty_;
    std::unique_ptr<LinkedStreamArray> gc_alloc_;

    uint32_t f_string_empty_ = 0;
    uint32_t f_string_len_ = 0;
    uint32_t f_string_first_ = 0;
    uint32_t f_little_endian_ = 0;
    uint32_t f_pair_bytes_ = 0;
    uint32_t f_pair_casing_ = 0;
    uint32_t f_closure_9_ = 0;
    uint32_t f_closure_action_ = 0;
    uint32_t f_handle_type_ = 0;
    uint32_t f_th_addr_ = 0;
    uint32_t f_rt_handle_ = 0;
    uint32_t f_mt_flags_ = 0;
};

Cell Program::execute_body(Id id, Args args, RuntimeContext& ctx, uint32_t depth, uint8_t closed_elem) const {
    const auto& node = at(id);
    const auto& fn = node.function;
    const auto& m = *fn.method;
    const auto& c = node.contract;
    const auto& code = fn.code;
    std::array<Cell, max_locals> locals{};
    for (size_t i = 0; i < c.types.size(); ++i) locals[i].kind = c.types[i];
    std::array<Cell, max_stack> stack{};
    size_t sp = 0;

    // Self storage for value constructors
    Cell self{};
    const bool is_ros_ctor = id >= Id::RosCtorArray && id <= Id::RosCtorRefLen;
    const bool is_span_ctor = id == Id::SpanCtorArray || id == Id::SpanCtorRefLen;
    if (is_ros_ctor) {
        self.kind = closed_elem == 3 ? K::RosChar : K::RosByte;
        self.span.is_char = closed_elem == 3;
    } else if (is_span_ctor) {
        self.kind = closed_elem == 3 ? K::SpanChar : K::SpanByte;
        self.span.is_char = closed_elem == 3;
        self.span.writable = true;
    } else if (id == Id::ValueTupleCtor) {
        self.kind = K::Tuple;
    } else if (id == Id::RuntimeHandleCtor) {
        self.kind = K::RuntimeHandle;
    } else if (id == Id::TypeHandleCtor) {
        self.kind = K::TypeHandle;
    } else if (id == Id::ClosureCtor) {
        self = {K::ClosureObj, 1};
    }

    const auto push = [&](Cell v) { stack[sp++] = v; };
    const auto pop = [&]() -> Cell { return stack[--sp]; };
    const auto resolve_cell_ref = [&](const Cell& ref) -> Cell* {
        // aux == 1 => args[ref.id]; aux == 2 => locals[ref.id]; aux == 3 => &self
        if (ref.aux == 1) return &args[ref.id];
        if (ref.aux == 2) return &locals[ref.id];
        if (ref.aux == 3) return &self;
        return nullptr;
    };

    for (size_t pc = 0; pc < code.size();) {
        if (pc >= node.dead_begin && pc < node.dead_end)
            throw ir::Error{5, m.token, code[pc].il, "unreachable hardware or non-primitive branch", &core_->image};
        const auto& ins = code[pc];
        const auto& step = node.steps[pc];
        const auto op = ins.op;
        const auto arg = ins.operand;
        if (!ctx.host.budget) throw ir::Error{7, m.token, ins.il, "convert hex instruction limit", &core_->image};
        --ctx.host.budget;

        size_t next = pc + 1;
        if ((op >= 2 && op <= 5) || op == 0x0e) {
            if (arg == 0 && (is_ros_ctor || is_span_ctor || id == Id::ValueTupleCtor ||
                             id == Id::RuntimeHandleCtor || id == Id::TypeHandleCtor ||
                             id == Id::ClosureCtor)) {
                push({c.parameters[0], self.id, 0, 3});
            } else {
                push(args[arg]);
            }
        } else if (op == 0x10) {
            args[arg] = pop();
        } else if (op == 0x0f) {
            const auto pk = c.parameters[arg];
            K rk = K::IntRef;
            if (pk == K::RosByte) rk = K::RosByteRef;
            else if (pk == K::RosChar) rk = K::RosCharRef;
            else if (pk == K::SpanByte) rk = K::SpanByteRef;
            else if (pk == K::SpanChar) rk = K::SpanCharRef;
            else if (pk == K::Pair) rk = K::PairRef;
            else if (pk == K::RuntimeHandle) rk = K::RuntimeHandleRef;
            if (rk == K::PairRef) {
                push({K::PairRef, args[arg].id, 0, 0});
            } else if (rk == K::IntRef) {
                push({K::IntRef, args[arg].id, 0, 4});
            } else if (rk == K::RuntimeHandleRef) {
                push({K::RuntimeHandleRef, args[arg].id, 0, 0});
            } else {
                Cell ref{rk, arg, 0, 0};
                ref.span = args[arg].span;
                push(ref);
            }
        } else if ((op >= 6 && op <= 9) || op == 0x11) {
            push(locals[arg]);
        } else if ((op >= 10 && op <= 13) || op == 0x13) {
            locals[arg] = pop();
        } else if (op == 0x12) {
            const auto lk = c.types[arg];
            if (lk == K::Pair) {
                if (!locals[arg].id) {
                    ctx.pairs.push_back(PairValue{});
                    locals[arg].id = static_cast<uint32_t>(ctx.pairs.size());
                }
                push({K::PairRef, locals[arg].id, 0, 0});
            } else if (lk == K::Int) {
                if (!locals[arg].aux) {
                    ctx.scratch_ints.push_back(locals[arg].id);
                    locals[arg].aux = static_cast<uint32_t>(ctx.scratch_ints.size());
                } else {
                    ctx.scratch_ints[locals[arg].aux - 1] = locals[arg].id;
                }
                push({K::IntRef, locals[arg].aux - 1, 0, 6});
            } else if (lk == K::RosByte || lk == K::RosChar) {
                const bool for_init = pc + 1 < code.size() && code[pc + 1].op == 0xfe15;
                Cell ref{lk == K::RosByte ? K::RosByteRef : K::RosCharRef, arg, 0, for_init ? 2u : 0u};
                ref.span = locals[arg].span;
                push(ref);
            } else if (lk == K::TypeHandle) {
                push({K::TypeHandleRef, locals[arg].id, 0, 0});
            }
        } else if (op == 0xfe15) {
            const auto ref = pop();
            if (ref.kind == K::PairRef) {
                ctx.pairs.at(ref.id - 1) = PairValue{};
            } else if (auto* target_cell = resolve_cell_ref(ref)) {
                target_cell->span = SpanData{};
                target_cell->span.is_char = (target_cell->kind == K::RosChar || target_cell->kind == K::SpanChar);
                target_cell->span.writable = (target_cell->kind == K::SpanByte || target_cell->kind == K::SpanChar);
            }
        } else if (op == 0x14) {
            push({K::Text, 0});
        } else if (op >= 0x15 && op <= 0x20) {
            push({K::Int, arg});
        } else if (op == 0x72) {
            push({K::Text, ctx.host.strings.symbol(step.literal)});
        } else if (op == 0x25) {
            push(stack[sp - 1]);
        } else if (op == 0x26) {
            (void)pop();
        } else if (op == 0xd0) {
            push({K::RuntimeHandle, id == Id::TypeHandleOf ? string_type_tok : byte_type_tok});
        } else if (op == 0xfe06) {
            push({K::FuncPtr, step.token});
        } else if (op == 0x8c) {
            push({K::BoxInt, pop().id});
        } else if (op == 0x8e) {
            const auto arr = pop();
            if (!arr.id) throw ir::Error{6, m.token, ins.il, "System.NullReferenceException", &core_->image};
            push({K::Native, ctx.host.bytes.size(arr.id)});
        } else if (op == 0x69) {
            push({K::Int, pop().id});
        } else if (op == 0x6e) {
            // CLI conv.u8 zero-extends Int32 to UInt64.
            push({K::Wide, pop().id, 0});
        } else if (op == 0xd1) {
            push({K::Int, pop().id & 0xffffu});
        } else if (op == 0xd2) {
            push({K::Int, pop().id & 0xffu});
        } else if (op == 0xd3 || op == 0xe0) {
            const auto v = pop();
            if (id == Id::RuntimeHandleGetValue) push({K::TypeAddress, v.id});
            else push({K::Native, v.id});
        } else if (op == 0x65) {
            push({K::Int, 0u - pop().id});
        } else if (op == 0x58 || op == 0x59 || op == 0x5a || op == 0x5b ||
                   op == 0x5f || op == 0x60 || op == 0x62 || op == 0x64) {
            const auto rhs = pop();
            const auto lhs = pop();
            if (op == 0x58 && lhs.kind == K::Wide) {
                const uint64_t a = (uint64_t{lhs.high} << 32) | lhs.id;
                const uint64_t b = (uint64_t{rhs.high} << 32) | rhs.id;
                const uint64_t s = a + b;
                push({K::Wide, static_cast<uint32_t>(s), static_cast<uint32_t>(s >> 32)});
            } else if (op == 0x5f && lhs.kind == K::TypeAddress) {
                // Concrete TypeDef handle is aligned to 4 (bit 1 clear => not TypeDesc).
                push({K::Native, (lhs.id << 2) & rhs.id});
            } else {
                uint32_t r = 0;
                switch (op) {
                case 0x58: r = lhs.id + rhs.id; break;
                case 0x59: r = lhs.id - rhs.id; break;
                case 0x5a: r = lhs.id * rhs.id; break;
                case 0x5b: {
                    const auto a = static_cast<int32_t>(lhs.id);
                    const auto b = static_cast<int32_t>(rhs.id);
                    if (!b) throw ir::Error{6, m.token, ins.il, "System.DivideByZeroException", &core_->image};
                    if (a == INT32_MIN && b == -1)
                        throw ir::Error{6, m.token, ins.il, "System.OverflowException", &core_->image};
                    r = static_cast<uint32_t>(a / b);
                    break;
                }
                case 0x5f: r = lhs.id & rhs.id; break;
                case 0x60: r = lhs.id | rhs.id; break;
                case 0x62: r = lhs.id << (rhs.id & 31u); break;
                case 0x64: r = lhs.id >> (rhs.id & 31u); break;
                default: break;
                }
                push({K::Int, r});
            }
        } else if (op == 0xfe01 || op == 0xfe02 || op == 0xfe03 || op == 0xfe04) {
            const auto rhs = pop();
            const auto lhs = pop();
            bool res = false;
            if (op == 0xfe01) res = lhs.id == rhs.id;
            else if (op == 0xfe02) res = static_cast<int32_t>(lhs.id) > static_cast<int32_t>(rhs.id);
            else if (op == 0xfe03) res = lhs.id > rhs.id;
            else res = static_cast<int32_t>(lhs.id) < static_cast<int32_t>(rhs.id);
            push({K::Int, static_cast<uint32_t>(res)});
        } else if (op == 0x47) {
            const auto ref = pop();
            push({K::Int, read_byte_elem(ref.span, ctx, m, ins.il)});
        } else if (op == 0x49) {
            const auto ref = pop();
            push({K::Int, read_char_elem(ref.span, ctx, m, ins.il)});
        } else if (op == 0x4a) {
            const auto ref = pop();
            uint32_t val = 0;
            if (ref.aux == 4) val = ref.id;
            else if (ref.aux == 5) val = static_cast<uint32_t>(ctx.host.read_out(ref.id));
            else if (ref.aux == 6) val = ctx.scratch_ints.at(ref.id);
            else val = ref.id;
            push({K::Int, val});
        } else if (op == 0x52) {
            const auto val = pop();
            const auto ref = pop();
            write_byte_elem(ref.span, static_cast<uint8_t>(val.id & 0xffu), ctx, m, ins.il);
        } else if (op == 0x53) {
            const auto val = pop();
            const auto ref = pop();
            write_char_elem(ref.span, static_cast<uint16_t>(val.id & 0xffffu), ctx, m, ins.il);
        } else if (op == 0x54) {
            const auto val = pop();
            const auto ref = pop();
            if (ref.aux == 5) {
                ctx.host.write_out(ref.id, static_cast<int32_t>(val.id));
            } else if (ref.aux == 6) {
                ctx.scratch_ints.at(ref.id) = val.id;
            } else {
                throw ir::Error{3, m.token, ins.il, "invalid convert hex stind.i4 target", &core_->image};
            }
        } else if (op == 0x7e) {
            switch (step.field) {
            case FieldKind::StringEmpty: push({K::Text, ctx.host.strings.symbol(u"")}); break;
            case FieldKind::BitConverterLittleEndian: push({K::Int, 1}); break;
            case FieldKind::ClosureInstance:
                ensure_closure_cctor(m, ins, ctx, depth);
                push({K::ClosureObj, closure_field(ctx, f_closure_9_)});
                break;
            case FieldKind::ClosureAction: {
                ensure_closure_cctor(m, ins, ctx, depth);
                const auto cached = closure_field(ctx, f_closure_action_);
                push({K::SpanAction, cached, cached ? at(Id::ClosureLambda).function.method->token : 0u});
                break;
            }
            default: break;
            }
        } else if (op == 0x7f) {
            Cell ptr{K::FieldPtr, 0};
            ptr.span = {SpanDomain::StaticTable, 0, 0, static_cast<uint32_t>(ctx.hex_table.size()), false, false, false};
            push(ptr);
        } else if (op == 0x80) {
            const auto val = pop();
            if (step.field == FieldKind::ClosureInstance) closure_field(ctx, f_closure_9_) = val.id ? val.id : 1u;
            else if (step.field == FieldKind::ClosureAction) closure_field(ctx, f_closure_action_) = val.id ? val.id : 1u;
        } else if (op == 0x7c) {
            const auto str = pop();
            if (!str.id && !str.pending)
                throw ir::Error{6, m.token, ins.il, "System.NullReferenceException", &core_->image};
            Cell ref{K::CharRef, str.id, 0, 0, str.pending};
            if (str.pending) {
                ref.span = {SpanDomain::PendingString, 0, 0, static_cast<uint32_t>(ctx.pending.text.size()), true, true, false};
            } else {
                const auto len = static_cast<uint32_t>(ctx.host.strings.text(str.id).size());
                ref.span = {SpanDomain::StringChars, str.id, 0, len, false, true, false};
            }
            push(ref);
        } else if (op == 0x7b) {
            const auto recv = pop();
            switch (step.field) {
            case FieldKind::StringLength: {
                if (!recv.id && !recv.pending)
                    throw ir::Error{6, m.token, ins.il, "System.NullReferenceException", &core_->image};
                const auto len = recv.pending ? static_cast<uint32_t>(ctx.pending.text.size())
                                              : static_cast<uint32_t>(ctx.host.strings.text(recv.id).size());
                push({K::Int, len});
                break;
            }
            case FieldKind::PairBytes: {
                Cell s{K::RosByte};
                s.span = ctx.pairs.at(recv.id - 1).bytes;
                push(s);
                break;
            }
            case FieldKind::PairCasing:
                push({K::Int, ctx.pairs.at(recv.id - 1).casing});
                break;
            case FieldKind::TupleItem1: push({K::Int, recv.id}); break;
            case FieldKind::TupleItem2: push({K::Int, recv.high}); break;
            case FieldKind::RosRef: case FieldKind::SpanRef: {
                const auto* cell = resolve_cell_ref(recv);
                const auto& sp_data = cell ? cell->span : recv.span;
                Cell r{sp_data.is_char ? K::CharRef : K::ByteRef};
                r.span = sp_data;
                push(r);
                break;
            }
            case FieldKind::RosLen: case FieldKind::SpanLen: {
                const auto* cell = resolve_cell_ref(recv);
                const auto& sp_data = cell ? cell->span : recv.span;
                push({K::Int, sp_data.length});
                break;
            }
            case FieldKind::RuntimeType: {
                const auto* cell = resolve_cell_ref(recv);
                push({K::StringType, cell ? cell->id : recv.id});
                break;
            }
            case FieldKind::TypeAddress: {
                const auto* cell = resolve_cell_ref(recv);
                push({K::TypeAddress, cell ? cell->id : recv.id});
                break;
            }
            case FieldKind::RuntimeAddress:
                push({K::TypeAddress, recv.id});
                break;
            case FieldKind::MethodTableFlags:
                // System.Byte is a sealed ValueType: Flags & 0xC0000 == 0x40000.
                push({K::Int, recv.id == byte_type_tok ? 0x40000u : 0u});
                break;
            default: break;
            }
        } else if (op == 0x7d) {
            const auto val = pop();
            const auto recv = pop();
            switch (step.field) {
            case FieldKind::PairBytes: ctx.pairs.at(recv.id - 1).bytes = val.span; break;
            case FieldKind::PairCasing: ctx.pairs.at(recv.id - 1).casing = val.id; break;
            case FieldKind::TupleItem1: self.id = val.id; break;
            case FieldKind::TupleItem2: self.high = val.id; break;
            case FieldKind::RosRef: case FieldKind::SpanRef:
                self.span = val.span;
                if (step.field == FieldKind::RosRef) self.span.writable = false;
                break;
            case FieldKind::RosLen: case FieldKind::SpanLen:
                if (val.id > self.span.length)
                    throw ir::Error{3, m.token, ins.il, "convert hex span length exceeds owner", &core_->image};
                self.span.length = val.id;
                break;
            case FieldKind::RuntimeType: case FieldKind::TypeAddress:
                self.id = val.id;
                break;
            default: break;
            }
        } else if (op == 0x28 || op == 0x6f || op == 0x73) {
            const auto& child = at(step.target).contract;
            const bool ctor_value = step.target == Id::RuntimeHandleCtor || step.target == Id::TypeHandleCtor ||
                                    step.target == Id::ValueTupleCtor || step.target == Id::ClosureCtor ||
                                    (step.target >= Id::RosCtorArray && step.target <= Id::RosCtorRefLen) ||
                                    step.target == Id::SpanCtorArray || step.target == Id::SpanCtorRefLen;
            const size_t first_param = ctor_value ? 1u : 0u;
            Args call_args{};
            for (size_t k = child.parameters.size(); k > first_param; --k) call_args[k - 1] = pop();
            if (op == 0x6f && !ins.constraint && !ctor_value && !call_args[0].id && !call_args[0].pending)
                throw ir::Error{6, m.token, ins.il, "System.NullReferenceException", &core_->image};
            uint8_t child_elem = step.elem_tag;
            if (child_elem == 0x13 || !child_elem) child_elem = closed_elem;
            Cell result = invoke_call(m, ins, step.target, child_elem, call_args, ctx, depth);
            for (size_t i = 0; i < c.types.size(); ++i) {
                if (c.types[i] == K::Int && locals[i].aux)
                    locals[i].id = ctx.scratch_ints[locals[i].aux - 1];
            }
            if (result.kind != K::Void) push(result);
        } else if (op == 0x2b || op == 0x38) {
            next = ins.target;
        } else if (op == 0x2c || op == 0x2d || op == 0x39 || op == 0x3a) {
            const auto v = pop();
            const bool truthy = v.id != 0 || v.pending;
            if (truthy == (op == 0x2d || op == 0x3a)) next = ins.target;
        } else if ((op >= 0x2e && op <= 0x37) || (op >= 0x3b && op <= 0x44)) {
            const auto rhs = pop();
            const auto lhs = pop();
            const auto norm = op >= 0x3b ? op - 13u : op;
            bool take = false;
            if (lhs.kind == K::Wide) {
                const uint64_t a = (uint64_t{lhs.high} << 32) | lhs.id;
                const uint64_t b = (uint64_t{rhs.high} << 32) | rhs.id;
                take = a <= b;
            } else {
                const auto sa = static_cast<int32_t>(lhs.id);
                const auto sb = static_cast<int32_t>(rhs.id);
                switch (norm) {
                case 0x2e: take = lhs.id == rhs.id; break;
                case 0x2f: take = sa >= sb; break;
                case 0x30: take = sa > sb; break;
                case 0x31: take = sa <= sb; break;
                case 0x32: take = sa < sb; break;
                case 0x33: take = lhs.id != rhs.id; break;
                case 0x34: take = lhs.id >= rhs.id; break;
                case 0x35: take = lhs.id > rhs.id; break;
                case 0x36: take = lhs.id <= rhs.id; break;
                case 0x37: take = lhs.id < rhs.id; break;
                default: break;
                }
            }
            if (take) next = ins.target;
        } else if (op == 0x45) {
            const auto selector = pop().id;
            if (selector < ins.targets.size()) next = ins.targets[selector];
        } else if (op == 0x2a) {
            Cell ret{};
            if (c.result != K::Void) ret = pop();
            else if (is_ros_ctor || is_span_ctor || id == Id::ValueTupleCtor ||
                     id == Id::RuntimeHandleCtor || id == Id::TypeHandleCtor || id == Id::ClosureCtor) {
                ret = self;
            }
            if (id == Id::StringCreate && ret.pending) {
                ret = {K::Text, ctx.pending.publish(ctx.host.strings)};
            }
            return ret;
        } else if (op == 0x7a) {
            const auto err = pop();
            if (ctx.host.trace_throw) ctx.host.trace_throw(m, ins.il);
            const char* reason = err.kind == K::FormatError ? format_exc :
                                 err.kind == K::NullError ? null_exc : range_exc;
            throw LinkedConvertHex::Failure{
                {6, m.token, ins.il, reason, &core_->image},
                err.id, err.high, err.aux, err.pending};
        }
        pc = next;
    }
    throw ir::Error{3, m.token, 0, "convert hex body fell through", &core_->image};
}

}  // namespace convert_hex_il

struct LinkedConvertHex::Shared final {
    explicit Shared(const Module& core) : program(core) {}
    convert_hex_il::Program program;
};

std::shared_ptr<const LinkedConvertHex::Shared> LinkedConvertHex::share(const Module& core) {
    return std::make_shared<Shared>(core);
}

LinkedConvertHex::LinkedConvertHex(const Module& core, uint32_t declaration)
    : LinkedConvertHex(share(core), declaration) {}

LinkedConvertHex::LinkedConvertHex(std::shared_ptr<const Shared> shared, uint32_t declaration)
    : shared_(std::move(shared)) {
    using convert_hex_il::Id;
    for (uint8_t i = 0; i <= static_cast<uint8_t>(Id::FromHexStatusByteSpan); ++i) {
        if (shared_->program.at(static_cast<Id>(i)).function.method->token == declaration) {
            root_ = i;
            return;
        }
    }
    throw metadata::ParseError{5, 0, "invalid convert hex root"};
}

const Method& LinkedConvertHex::target() const {
    return *shared_->program.at(static_cast<convert_hex_il::Id>(root_)).function.method;
}

const Image& LinkedConvertHex::image() const {
    return *shared_->program.at(static_cast<convert_hex_il::Id>(root_)).function.origin;
}

size_t LinkedConvertHex::bytes() const { return shared_->program.bytes; }

LinkedConvertHex::ResultKind LinkedConvertHex::result_kind() const {
    using convert_hex_il::Id;
    const auto id = static_cast<Id>(root_);
    if (id <= Id::ToHexLowerSpan) return ResultKind::String;
    if (id <= Id::TryToHexLowerBytes) return ResultKind::Boolean;
    if (id <= Id::FromHexByteSpan) return ResultKind::ByteArray;
    return ResultKind::OperationStatus;
}

uint32_t LinkedConvertHex::expected_arity() const {
    return static_cast<uint32_t>(
        shared_->program.at(static_cast<convert_hex_il::Id>(root_)).contract.parameters.size());
}

bool LinkedConvertHex::matches_call(const Call& call) const {
    using convert_hex_il::Id;
    if (!candidate(call) || call.signature.instance ||
        call.signature.parameters.size() != expected_arity()) return false;
    const auto id = static_cast<Id>(root_);
    const auto& params = call.signature.parameters;
    const auto res = call.signature.result.kind;
    switch (id) {
    case Id::ToHexArray:
        return call.id == 0x20002u && res == Kind::String && params[0].kind == Kind::ByteArray;
    case Id::ToHexArrayRange:
        return call.id == 0x20002u && res == Kind::String && params[0].kind == Kind::ByteArray &&
               params[1].kind == Kind::I32 && params[2].kind == Kind::I32;
    case Id::ToHexSpan:
        return call.id == 0x20002u && res == Kind::String && params[0].kind == Kind::ReadOnlyByteSpan;
    case Id::ToHexLowerArray:
        return call.id == 0x20003u && res == Kind::String && params[0].kind == Kind::ByteArray;
    case Id::ToHexLowerArrayRange:
        return call.id == 0x20003u && res == Kind::String && params[0].kind == Kind::ByteArray &&
               params[1].kind == Kind::I32 && params[2].kind == Kind::I32;
    case Id::ToHexLowerSpan:
        return call.id == 0x20003u && res == Kind::String && params[0].kind == Kind::ReadOnlyByteSpan;
    case Id::TryToHexChars:
        return call.id == 0x20002u && res == Kind::I32 && params[0].kind == Kind::ReadOnlyByteSpan &&
               params[1].kind == Kind::CharSpan && params[2].kind == Kind::ByRef;
    case Id::TryToHexBytes:
        return call.id == 0x20002u && res == Kind::I32 && params[0].kind == Kind::ReadOnlyByteSpan &&
               params[1].kind == Kind::ByteSpan && params[2].kind == Kind::ByRef;
    case Id::TryToHexLowerChars:
        return call.id == 0x20003u && res == Kind::I32 && params[0].kind == Kind::ReadOnlyByteSpan &&
               params[1].kind == Kind::CharSpan && params[2].kind == Kind::ByRef;
    case Id::TryToHexLowerBytes:
        return call.id == 0x20003u && res == Kind::I32 && params[0].kind == Kind::ReadOnlyByteSpan &&
               params[1].kind == Kind::ByteSpan && params[2].kind == Kind::ByRef;
    case Id::FromHexString:
        return call.id == 0x20004u && res == Kind::ByteArray && params[0].kind == Kind::String;
    case Id::FromHexCharSpan:
        return call.id == 0x20004u && res == Kind::ByteArray && params[0].kind == Kind::ReadOnlyCharSpan;
    case Id::FromHexByteSpan:
        return call.id == 0x20004u && res == Kind::ByteArray && params[0].kind == Kind::ReadOnlyByteSpan;
    case Id::FromHexStatusString:
        return call.id == 0x20004u && res == Kind::I32 && params[0].kind == Kind::String &&
               params[1].kind == Kind::ByteSpan && params[2].kind == Kind::ByRef && params[3].kind == Kind::ByRef;
    case Id::FromHexStatusCharSpan:
        return call.id == 0x20004u && res == Kind::I32 && params[0].kind == Kind::ReadOnlyCharSpan &&
               params[1].kind == Kind::ByteSpan && params[2].kind == Kind::ByRef && params[3].kind == Kind::ByRef;
    case Id::FromHexStatusByteSpan:
        return call.id == 0x20004u && res == Kind::I32 && params[0].kind == Kind::ReadOnlyByteSpan &&
               params[1].kind == Kind::ByteSpan && params[2].kind == Kind::ByRef && params[3].kind == Kind::ByRef;
    default: return false;
    }
}

uint32_t LinkedConvertHex::execute(const Input& input, Host& host) const {
    using namespace convert_hex_il;
    const auto id = static_cast<Id>(root_);
    RuntimeContext ctx{input, host, shared_->program.core(), shared_->program.hex_table()};
    Args args{};
    const auto make_src_bytes = [&]() -> Cell {
        Cell c{K::RosByte};
        c.span = {SpanDomain::CallerByte, 0, 0, input.source_bytes.length, false, false, false};
        return c;
    };
    const auto make_dst_bytes = [&]() -> Cell {
        Cell c{K::SpanByte};
        c.span = {SpanDomain::CallerByte, 0, 0, input.dest_bytes.length, true, false, true};
        return c;
    };
    const auto make_src_chars = [&]() -> Cell {
        Cell c{K::RosChar};
        c.span = {SpanDomain::CallerChar, input.source_chars.owner, 0, input.source_chars.length, false, true, false};
        return c;
    };
    const auto make_dst_chars = [&]() -> Cell {
        Cell c{K::SpanChar};
        c.span = {SpanDomain::CallerChar, input.dest_chars.owner, 0, input.dest_chars.length, true, true, true};
        return c;
    };
    switch (id) {
    case Id::ToHexArray: case Id::ToHexLowerArray:
        args[0] = {K::ByteArray, input.handle};
        break;
    case Id::ToHexArrayRange: case Id::ToHexLowerArrayRange:
        args[0] = {K::ByteArray, input.handle};
        args[1] = {K::Int, input.first};
        args[2] = {K::Int, input.second};
        break;
    case Id::ToHexSpan: case Id::ToHexLowerSpan:
        args[0] = make_src_bytes();
        break;
    case Id::TryToHexChars: case Id::TryToHexLowerChars:
        args[0] = make_src_bytes();
        args[1] = make_dst_chars();
        args[2] = {K::IntRef, 0, 0, 5};
        break;
    case Id::TryToHexBytes: case Id::TryToHexLowerBytes:
        args[0] = make_src_bytes();
        args[1] = make_dst_bytes();
        args[2] = {K::IntRef, 0, 0, 5};
        break;
    case Id::FromHexString:
        args[0] = {K::Text, input.handle};
        break;
    case Id::FromHexCharSpan:
        args[0] = make_src_chars();
        break;
    case Id::FromHexByteSpan:
        args[0] = make_src_bytes();
        break;
    case Id::FromHexStatusString:
        args[0] = {K::Text, input.handle};
        args[1] = make_dst_bytes();
        args[2] = {K::IntRef, 0, 0, 5};
        args[3] = {K::IntRef, 1, 0, 5};
        break;
    case Id::FromHexStatusCharSpan:
        args[0] = make_src_chars();
        args[1] = make_dst_bytes();
        args[2] = {K::IntRef, 0, 0, 5};
        args[3] = {K::IntRef, 1, 0, 5};
        break;
    case Id::FromHexStatusByteSpan:
        args[0] = make_src_bytes();
        args[1] = make_dst_bytes();
        args[2] = {K::IntRef, 0, 0, 5};
        args[3] = {K::IntRef, 1, 0, 5};
        break;
    default:
        throw StorageError{3, "invalid convert hex entry"};
    }
    const auto result = shared_->program.execute_body(id, args, ctx, host.available);
    return result.id;
}

}  // namespace novaclr::vm::typed
