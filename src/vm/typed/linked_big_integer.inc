// Included by linked_type_test.cpp. Executes original .NET 10.0.14
// System.Runtime.Numerics.dll and System.Private.CoreLib.dll IL for
// System.Numerics.BigInteger. Internal uint[] _bits arrays are allocated
// directly on NovaCLR's GC Storage heap; all pointers and spans are
// bounds-checked without raw host pointer arithmetic.

namespace {
namespace linked_bigint {

constexpr uint32_t max_depth = 64;
constexpr uint32_t max_il_size = 4096;
constexpr uint32_t max_stack_depth = 16;
constexpr uint32_t max_locals_count = 40;
constexpr uint32_t max_localloc_single = 65536;
constexpr uint32_t max_localloc_total = 512u * 1024u;
constexpr uint32_t max_uint_array_len = 65536;
constexpr size_t max_trace_events = 262144;

constexpr std::string_view numerics_identity =
    "System.Runtime.Numerics, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
constexpr std::string_view runtime_identity =
    "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
constexpr std::string_view memory_identity =
    "System.Memory, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
constexpr std::string_view intrinsics_identity =
    "System.Runtime.Intrinsics, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";

uint32_t read_compressed(const std::vector<uint8_t>& bytes, size_t& pos, size_t end) {
    require(pos < end, "truncated BigInteger signature");
    const uint8_t b0 = bytes[pos++];
    if ((b0 & 0x80u) == 0) return b0;
    if ((b0 & 0xc0u) == 0x80u) {
        require(pos < end, "truncated BigInteger signature");
        return ((uint32_t{b0 & 0x3fu}) << 8) | bytes[pos++];
    }
    require((b0 & 0xe0u) == 0xc0u && end - pos >= 3, "truncated BigInteger signature");
    const uint32_t b1 = bytes[pos++];
    const uint32_t b2 = bytes[pos++];
    const uint32_t b3 = bytes[pos++];
    return ((uint32_t{b0 & 0x1fu}) << 24) | (b1 << 16) | (b2 << 8) | b3;
}

uint32_t decode_type_def_or_ref(uint32_t coded) {
    const uint32_t tag = coded & 3u;
    const uint32_t rid = coded >> 2;
    require(rid != 0 && (tag == 0 || tag == 1 || tag == 2), "invalid BigInteger type token");
    return (tag == 0 ? 0x02000000u : tag == 1 ? 0x01000000u : 0x1b000000u) | rid;
}

int32_t to_i32(uint64_t v) noexcept {
    const uint32_t u = static_cast<uint32_t>(v);
    return u <= 0x7fffffffu ? static_cast<int32_t>(u) : -1 - static_cast<int32_t>(~u);
}

int64_t to_i64(uint64_t v) noexcept {
    return v <= 0x7fffffffffffffffu ? static_cast<int64_t>(v) : -1 - static_cast<int64_t>(~v);
}

struct BodyKey {
    bool in_core = false;
    uint32_t token = 0;
    bool operator<(const BodyKey& o) const noexcept {
        return in_core != o.in_core ? in_core < o.in_core : token < o.token;
    }
    bool operator==(const BodyKey& o) const noexcept {
        return in_core == o.in_core && token == o.token;
    }
};

enum class VKind : uint8_t {
    Void, I32, I64, NativeInt,
    BigInt,      // sign (i32) + bits_ref (uint32_t GC Storage::array ref, 0 = null)
    Span,        // checked view over Space::{UIntArray,ByteArray,StackBytes,Localloc,RvaTable}
    Ptr,         // checked pointer/byref
    UIntArray,   // GC Storage::array(len) ref (0 = null)
    ByteArray,   // BytePool id (0 = null)
    HashState,   // 32-byte System.HashCode (_v1.._v4, _queue1.._queue3, _length)
    IndexVal,    // 4-byte System.Index (_value)
    RangeVal,    // 8-byte System.Range (Start._value, End._value)
    TupleI32,    // 8-byte ValueTuple<int, int>
    TupleBig,    // ValueTuple<BigInteger, BigInteger>
    BoxedBig,    // boxed BigInteger
    BoxedI32,    // boxed Int32 (for SR.Format / ThrowNegative)
    ObjectRef,   // null (u64=0) or non-BigInteger caller object (u64=1)
    String,      // interned string id (UINT32_MAX = null)
    TypeHandle,  // RuntimeTypeHandle / Type (FxResources.System.Runtime.Numerics.SR)
    ResManager,  // ResourceManager
    ArrayPool,   // ArrayPool<uint>.Shared
    Exception
};

enum class Space : uint8_t {
    None = 0,
    Frame = 1,
    UIntArray = 2,
    ByteArray = 3,
    StackBytes = 4,
    Localloc = 5,
    RvaTable = 6,
    OutBigInt = 7,
    OutI32 = 8
};

struct TypeDesc {
    VKind kind = VKind::Void;
    uint8_t stride = 0; // element stride (1 or 4) for Span
};

enum class FieldKind : uint8_t {
    None,
    BigSign,
    BigBits,
    BigStatic,          // s_bnMinInt, s_bnOneInt, s_bnZeroInt, s_bnMinusOneInt
    SrUsingKeys,        // System.SR.s_usingResourceKeys
    SrManager,          // System.SR.s_resourceManager
    BitConvLittleEndian,// System.BitConverter.IsLittleEndian
    TupleItem1,         // ValueTuple<T1,T2>.Item1
    TupleItem2,         // ValueTuple<T1,T2>.Item2
    HashSeed,           // System.HashCode.s_seed
    HashWord,           // System.HashCode._v1.._length (offset = word index 0..7)
    IndexValue,         // System.Index._value
    RangeStart,         // System.Range.<Start>k__BackingField
    RangeEnd,           // System.Range.<End>k__BackingField
    SpanRef,            // Span/ReadOnlySpan._reference
    SpanLen,            // Span/ReadOnlySpan._length
    RvaBytes            // BitOperations Log2DeBruijn FieldRVA table
};

struct FieldOp {
    FieldKind kind = FieldKind::None;
    uint8_t index = 0;
    uint32_t token = 0;
};

enum class ServiceKind : uint8_t {
    None,
    HardwareFalse,          // Vector512/256/128 IsHardwareAccelerated, X86Base/Lzcnt IsSupported
    UnreachableHw,          // Vector512/256/128 LoadUnsafe/StoreUnsafe/OnesComplement/get_Count, BitScanReverse, Lzcnt
    Is64BitProcess,         // Environment.get_Is64BitProcess -> 1
    IsRefOrContainsRefs,    // RuntimeHelpers.IsReferenceOrContainsReferences -> 0
    InteropGetRandomBytes,  // Interop.GetRandomBytes(byte*, int)
    RuntimeHelpersHashCode, // RuntimeHelpers.GetHashCode(object)
    TypeGetFromHandle,      // Type.GetTypeFromHandle(RuntimeTypeHandle)
    ResManagerCtor,         // new ResourceManager(Type)
    ResManagerGetString,    // ResourceManager.GetString(string)
    SrGetResourceString,    // CoreLib SR.GetResourceString(string)
    SrFormat2,              // CoreLib SR.Format(string, object, object)
    ArrayPoolShared,        // ArrayPool<uint>.get_Shared()
    ArrayPoolRent,          // ArrayPool<uint>.Rent(int)
    ArrayPoolReturn,        // ArrayPool<uint>.Return(uint[], bool)
    ArrayEmptyByte,         // Array.Empty<byte>()
    ArrayCopy,              // Array.Copy(Array, Array, int)
    SpanCtorPtr,            // new Span<T>(void*, int) / ReadOnlySpan<T>(void*, int)
    SpanCtorArray,          // new ReadOnlySpan<byte>(byte[]) / Span<T>.op_Implicit(T[]) / ReadOnlySpan<T>.op_Implicit(T[])
    SpanCtorRef,            // new ReadOnlySpan<uint>(in uint)
    SpanFromSpan,           // Span<T>.op_Implicit(Span<T>) -> ReadOnlySpan<T>
    SpanGetLength,          // Span/ROS.get_Length()
    SpanGetIsEmpty,         // Span/ROS.get_IsEmpty()
    SpanGetItem,            // Span/ROS.get_Item(int) -> ref T
    SpanSlice1,             // Span/ROS.Slice(int)
    SpanSlice2,             // Span/ROS.Slice(int, int)
    SpanClear,              // Span<uint>.Clear()
    SpanFill,               // Span<uint>.Fill(uint)
    SpanCopyTo,             // Span/ROS.CopyTo(Span<T>)
    SpanToArray,            // Span/ROS.ToArray() -> uint[]
    SpanOpEquality,         // ReadOnlySpan<uint>.op_Equality
    MemExtAsSpan1,          // MemoryExtensions.AsSpan(uint[])
    MemExtAsSpan3,          // MemoryExtensions.AsSpan(uint[], int, int)
    MemExtAsSpanRange,      // MemoryExtensions.AsSpan(uint[], Range) -> runs Range.GetOffsetAndLength!
    MemExtCopyTo,           // MemoryExtensions.CopyTo(uint[], Span<uint>)
    MemExtReverseByte,      // MemoryExtensions.Reverse<byte>(Span<byte>)
    MemExtSeqEqualU32,      // MemoryExtensions.SequenceEqual<uint>
    MemExtContainsExceptU32,// MemoryExtensions.ContainsAnyExcept<uint>
    MemExtIndexExceptU32,   // MemoryExtensions.IndexOfAnyExcept<uint>
    MemExtLastExceptU32,    // MemoryExtensions.LastIndexOfAnyExcept<uint>
    MemExtTrimStartU32,     // MemoryExtensions.TrimStart<uint>
    BinPrimRevSpanU32,      // BinaryPrimitives.ReverseEndianness(ROS<uint>, Span<uint>)
    MemoryMarshalGetRef,    // MemoryMarshal.GetReference(Span/ROS)
    MemoryMarshalAsBytes,   // MemoryMarshal.AsBytes<uint>(Span<uint>) -> Span<byte>
    MemoryMarshalWriteU32,  // MemoryMarshal.Write<uint>(Span<byte>, in uint)
    UnsafeAdd,              // Unsafe.Add<T>(ref T, int)
    UnsafeSubtract,         // Unsafe.Subtract<T>(ref T, nint)
    UnsafeByteOffset,       // Unsafe.ByteOffset<T>(ref T, ref T) -> nint
    UnsafeIsAddrLessThan,   // Unsafe.IsAddressLessThan<T>(ref T, ref T) -> bool
    UnsafeReadUnaligned,    // Unsafe.ReadUnaligned<int/uint>(ref byte)
    Int32IsNegative,        // Int32.INumberBase.IsNegative(int)
    Int32GetHashCode,       // Int32.GetHashCode()
    CtorOverflow0,          // new OverflowException()
    CtorOverflow1,          // new OverflowException(string)
    CtorArg2,               // new ArgumentException(string msg, string param)
    CtorArgNull1,           // new ArgumentNullException(string param)
    CtorArgOor1,            // new ArgumentOutOfRangeException(string param)
    CtorArgOor2,            // new ArgumentOutOfRangeException(string param, string msg)
    CtorArgOor3             // new ArgumentOutOfRangeException(string param, object actual, string msg)
};

struct CallOp {
    ServiceKind service = ServiceKind::None;
    BodyKey target{};
    uint8_t stride = 0;         // 1 or 4 for generic T (byte / uint / int)
    bool is_value_ctor = false;
    VKind ctor_kind = VKind::Void;
    bool tuple_big = false;     // true for ValueTuple<BigInteger, BigInteger>
};

struct InsOp {
    CallOp call;
    FieldOp field;
    uint32_t string_id = UINT32_MAX;
    VKind type_kind = VKind::Void;
    uint8_t type_stride = 0;
    uint32_t type_token = 0;
};

struct EhRegion {
    uint32_t kind = 0; // 0 = Catch, 2 = Finally
    uint32_t try_begin = 0;
    uint32_t try_end = 0;
    uint32_t handler_begin = 0;
    uint32_t handler_end = 0;
};

struct Body {
    bool in_core = false;
    Function fn;
    std::vector<TypeDesc> args;
    TypeDesc result;
    std::vector<TypeDesc> locals;
    std::vector<InsOp> ops;
    std::vector<EhRegion> handlers;
};

struct ManagedThrow {
    const char* reason = nullptr;
    std::u16string message;
    std::u16string parameter;
    int32_t hresult = 0;
    const Image* image = nullptr;
    const Method* method = nullptr;
    uint32_t il = 0;
    bool has_actual_i32 = false;
    int32_t actual_i32 = 0;
};

int32_t default_hresult(std::string_view name) noexcept {
    if (name == "System.DivideByZeroException") return static_cast<int32_t>(0x80020012u);
    if (name == "System.OverflowException") return static_cast<int32_t>(0x80131516u);
    if (name == "System.ArgumentNullException") return static_cast<int32_t>(0x80004003u);
    if (name == "System.ArgumentOutOfRangeException") return static_cast<int32_t>(0x80131502u);
    if (name == "System.ArgumentException") return static_cast<int32_t>(0x80070057u);
    if (name == "System.InvalidCastException") return static_cast<int32_t>(0x80004002u);
    return static_cast<int32_t>(0x80131500u);
}

bool supported_member_id(uint32_t id) noexcept {
    if (id >= std::size(big_integer::members)) return false;
    const auto& m = big_integer::members[id];
    using Op = big_integer::Op;
    switch (m.op) {
    case Op::Construct:
        return m.args == "i" || m.args == "u" || m.args == "l" || m.args == "q" ||
               m.args == "a" || m.args == "rbb";
    case Op::From:
        return m.name == "op_Implicit" && m.args.size() == 1 &&
               m.args != "t" && m.args != "T";
    case Op::Zero: case Op::One: case Op::MinusOne:
    case Op::Sign: case Op::IsOne: case Op::IsZero: case Op::IsEven: case Op::IsOdd:
    case Op::IsNegative: case Op::IsPositive: case Op::IsPow2:
    case Op::Compare: case Op::Equal: case Op::NotEqual:
    case Op::Greater: case Op::Less: case Op::GreaterEqual: case Op::LessEqual:
    case Op::Hash:
    case Op::Plus: case Op::Negate: case Op::Abs: case Op::Inc: case Op::Dec:
    case Op::Max: case Op::Min: case Op::MaxMagnitude: case Op::MinMagnitude: case Op::CopySign:
    case Op::Add: case Op::Sub: case Op::Mul: case Op::Div: case Op::Rem: case Op::DivRem:
    case Op::Pow: case Op::Gcd:
    case Op::And: case Op::Or: case Op::Xor: case Op::Not:
    case Op::ShiftLeft: case Op::ShiftRight: case Op::LogicalRight:
    case Op::BitLength: case Op::ByteCount: case Op::Bytes: case Op::Write:
        return true;
    default:
        return false;
    }
}

}  // namespace linked_bigint
}  // namespace

struct LinkedBigInteger::Program {
    const Module& numerics;
    const Module& core;
    uint32_t bigint_type = 0;
    uint32_t sr_resource_type = 0;
    uint32_t hashcode_type = 0;
    uint32_t hashcode_seed_field = 0;
    uint32_t index_type = 0;
    uint32_t range_type = 0;
    uint32_t tuple2_type = 0;
    uint32_t ros_type = 0;
    uint32_t span_type = 0;
    uint32_t bigint_cctor = 0;
    uint32_t hashcode_cctor = 0;
    uint32_t range_get_offset_len = 0;
    uint32_t f_min_int = 0;
    uint32_t f_one_int = 0;
    uint32_t f_zero_int = 0;
    uint32_t f_minus_one_int = 0;
    std::vector<uint8_t> log2_debruijn;
    std::map<linked_bigint::BodyKey, linked_bigint::Body> bodies;
    std::map<uint32_t, const Method*> core_services; // CoreLib MethodDef token -> Method*
    std::vector<std::u16string> user_strings;
    std::map<std::pair<bool, uint32_t>, uint32_t> string_index;
    std::map<uint32_t, uint32_t> member_roots; // big_integer::members index -> Numerics MethodDef token
    std::map<uint32_t, size_t> member_bytes;

    Program(const Module& n, const Module& c) : numerics(n), core(c) {}
};

namespace {
namespace linked_bigint {

struct Binder {
    LinkedBigInteger::Program& prog;
    const Module& num;
    const Module& core;
    metadata::UserStringHeap num_strings;
    metadata::UserStringHeap core_strings;

    // Numerics TypeDef tokens
    uint32_t num_sr_type = 0;
    uint32_t num_throw_helper = 0;
    uint32_t num_calc_type = 0;
    uint32_t num_helpers_type = 0;
    uint32_t num_bytes_mode_type = 0;

    // CoreLib TypeDef tokens
    uint32_t core_bitops_type = 0;
    uint32_t core_math_type = 0;
    uint32_t core_i32_type = 0;
    uint32_t core_i64_type = 0;
    uint32_t core_u64_type = 0;
    uint32_t core_array_type = 0;
    uint32_t core_env_type = 0;
    uint32_t core_arg_oor_type = 0;
    uint32_t core_arg_null_type = 0;
    uint32_t core_arg_type = 0;
    uint32_t core_ovf_type = 0;
    uint32_t core_binprim_type = 0;
    uint32_t core_memext_type = 0;
    uint32_t core_marshal_type = 0;
    uint32_t core_unsafe_type = 0;
    uint32_t core_rt_helpers_type = 0;
    uint32_t core_array_pool_type = 0;
    uint32_t core_sr_type = 0;
    uint32_t core_interop_type = 0;
    uint32_t core_type_type = 0;
    uint32_t core_resmgr_type = 0;
    uint32_t core_object_type = 0;
    uint32_t core_x86base_type = 0;
    uint32_t core_lzcnt_type = 0;
    uint32_t core_v128_type = 0;
    uint32_t core_v256_type = 0;
    uint32_t core_v512_type = 0;
    uint32_t core_v128_g_type = 0;
    uint32_t core_v256_g_type = 0;
    uint32_t core_v512_g_type = 0;
    uint32_t core_in_attr_type = 0;
    uint32_t core_rtth_type = 0;

    std::map<std::pair<bool, uint32_t>, FieldOp> field_map;
    std::map<std::string, uint32_t> num_type_by_name;
    std::map<std::string, uint32_t> core_type_by_name;
    std::map<uint32_t, std::string> num_typeref_name;
    std::map<uint32_t, std::string> num_typeref_asm;

    Binder(LinkedBigInteger::Program& p)
        : prog(p), num(p.numerics), core(p.core),
          num_strings(p.numerics.pe), core_strings(p.core.pe) {}

    static std::string full_typedef_name(const Module& mod, uint32_t rid) {
        const auto& t = mod.tables;
        std::string name(t.string(t.get(2, rid, 1)));
        const auto ns = t.string(t.get(2, rid, 2));
        // Walk NestedClass table if nested
        for (uint32_t r = 1; r <= t.count(41); ++r) {
            if (t.get(41, r, 0) == rid) {
                return full_typedef_name(mod, t.get(41, r, 1)) + "+" + name;
            }
        }
        return ns.empty() ? name : (std::string(ns) + "." + name);
    }

    void index_types(const Module& mod, std::map<std::string, uint32_t>& out) {
        const auto& t = mod.tables;
        std::map<uint32_t, uint32_t> enclosing;
        for (uint32_t r = 1; r <= t.count(41); ++r)
            enclosing[t.get(41, r, 0)] = t.get(41, r, 1);
        auto build_name = [&](uint32_t rid) {
            std::vector<uint32_t> chain;
            uint32_t cur = rid;
            for (uint32_t guard = 0; guard < 16; ++guard) {
                chain.push_back(cur);
                const auto it = enclosing.find(cur);
                if (it == enclosing.end()) break;
                cur = it->second;
            }
            std::string res;
            const uint32_t root = chain.back();
            const auto ns = t.string(t.get(2, root, 2));
            if (!ns.empty()) { res.append(ns); res.push_back('.'); }
            for (size_t i = chain.size(); i > 0; --i) {
                if (i != chain.size()) res.push_back('+');
                res.append(t.string(t.get(2, chain[i - 1], 1)));
            }
            return res;
        };
        for (uint32_t r = 1; r <= t.count(2); ++r) {
            const auto full = build_name(r);
            out.emplace(full, 0x02000000u | r);
        }
    }

    void index_num_typerefs() {
        const auto& t = num.tables;
        std::function<std::pair<std::string, std::string>(uint32_t)> walk =
            [&](uint32_t rid) -> std::pair<std::string, std::string> {
            const uint32_t tok = 0x01000000u | rid;
            const auto it = num_typeref_name.find(tok);
            if (it != num_typeref_name.end()) return {it->second, num_typeref_asm[tok]};
            const uint32_t scope = t.get(1, rid, 0);
            const auto name = std::string(t.string(t.get(1, rid, 1)));
            const auto ns = std::string(t.string(t.get(1, rid, 2)));
            std::string full;
            std::string asm_id;
            if ((scope & 3u) == 3u) {
                auto parent = walk(scope >> 2);
                full = parent.first + "+" + name;
                asm_id = parent.second;
            } else if ((scope & 3u) == 2u) {
                asm_id = metadata::read_assembly_ref(num.pe, t, scope >> 2);
                full = ns.empty() ? name : (ns + "." + name);
            }
            num_typeref_name[tok] = full;
            num_typeref_asm[tok] = asm_id;
            return {full, asm_id};
        };
        for (uint32_t r = 1; r <= t.count(1); ++r) (void)walk(r);
    }

    uint32_t req_type(const std::map<std::string, uint32_t>& idx, const char* name) const {
        const auto it = idx.find(name);
        require(it != idx.end(), "missing required BigInteger/CoreLib type");
        return it->second;
    }

    uint32_t find_field(const Module& mod, uint32_t owner_tok, const char* name,
                        uint32_t expected_flags, std::initializer_list<uint32_t> sig_pat) const {
        const auto& t = mod.tables;
        const uint32_t owner_rid = owner_tok & mask;
        const uint32_t begin = t.get(2, owner_rid, 4);
        const uint32_t end = owner_rid < t.count(2) ? t.get(2, owner_rid + 1, 4) : t.count(4) + 1;
        uint32_t found = 0;
        for (uint32_t r = begin; r < end; ++r) {
            if (t.string(t.get(4, r, 1)) != name) continue;
            const uint32_t flg = t.get(4, r, 0);
            if (expected_flags != UINT32_MAX) require(flg == expected_flags, "unexpected BigInteger field flags");
            if (sig_pat.size() != 0) {
                const auto blob = t.blob(t.get(4, r, 2));
                size_t pos = blob.offset;
                const size_t bend = blob.offset + blob.size;
                for (uint32_t pat : sig_pat) {
                    if ((pat & 0xff000000u) != 0) {
                        const uint32_t tok = decode_type_def_or_ref(read_compressed(mod.image.bytes, pos, bend));
                        require(tok == pat, "unexpected BigInteger field type");
                    } else {
                        require(pos < bend && mod.image.bytes[pos++] == static_cast<uint8_t>(pat),
                                "unexpected BigInteger field signature");
                    }
                }
                require(pos == bend, "trailing bytes in BigInteger field signature");
            }
            require(!found, "duplicate BigInteger field");
            found = 0x04000000u | r;
        }
        require(found != 0, "missing required BigInteger field");
        return found;
    }

    // Compare a raw signature blob against a compact pattern.
    // Tokens (>= 0x01000000) match decoded TypeDefOrRef; 0xFFFFFFFFu matches any TypeDefOrRef.
    bool match_sig(const Module& mod, uint32_t blob_idx, const std::vector<uint32_t>& pat) const {
        const auto blob = mod.tables.blob(blob_idx);
        size_t pos = blob.offset;
        const size_t end = blob.offset + blob.size;
        for (uint32_t p : pat) {
            if (p == UINT32_MAX) {
                if (pos >= end) return false;
                try { (void)decode_type_def_or_ref(read_compressed(mod.image.bytes, pos, end)); }
                catch (...) { return false; }
            } else if ((p & 0xff000000u) != 0) {
                if (pos >= end) return false;
                uint32_t tok = 0;
                try { tok = decode_type_def_or_ref(read_compressed(mod.image.bytes, pos, end)); }
                catch (...) { return false; }
                if (tok != p) return false;
            } else {
                if (pos >= end || mod.image.bytes[pos++] != static_cast<uint8_t>(p)) return false;
            }
        }
        return pos == end;
    }

    static const Method& method_def(const Module& mod, uint32_t token) {
        const uint32_t rid = token & mask;
        require((token >> 24) == 6u && rid != 0 && rid <= mod.image.methods.size(), "missing method descriptor");
        return mod.image.methods[rid - 1u];
    }

    const Method& find_method(const Module& mod, uint32_t owner_tok, std::string_view name,
                              const std::vector<uint32_t>& sig_pat, uint32_t req_flags = UINT32_MAX) const {
        const auto& t = mod.tables;
        const uint32_t owner_rid = owner_tok & mask;
        const uint32_t begin = t.get(2, owner_rid, 5);
        const uint32_t end = owner_rid < t.count(2) ? t.get(2, owner_rid + 1, 5) : t.count(6) + 1;
        const Method* found = nullptr;
        for (uint32_t r = begin; r < end; ++r) {
            if (t.string(t.get(6, r, 3)) != name) continue;
            if (!match_sig(mod, t.get(6, r, 4), sig_pat)) continue;
            const auto& cand = method_def(mod, 0x06000000u | r);
            if (req_flags != UINT32_MAX) require((cand.flags & 0x19ffu) == req_flags, "unexpected method flags");
            require(!found, "ambiguous method match in BigInteger/CoreLib");
            found = &cand;
        }
        require(found != nullptr, "missing required method in BigInteger/CoreLib");
        return *found;
    }

    const Method& find_core_service(uint32_t owner_tok, std::string_view name,
                                    const std::vector<uint32_t>& sig_pat) {
        const auto& m = find_method(core, owner_tok, name, sig_pat);
        prog.core_services[m.token] = &m;
        return m;
    }

    // Resolve a Numerics TypeDef/TypeRef/TypeSpec token into a canonical CoreLib/Numerics name
    std::string resolve_num_type_name(uint32_t tok) const {
        const uint32_t tbl = tok >> 24;
        if (tbl == 2) {
            for (const auto& kv : num_type_by_name)
                if (kv.second == tok) return kv.first;
            throw metadata::ParseError{5, 0, "unknown Numerics TypeDef"};
        }
        if (tbl == 1) {
            const auto it = num_typeref_name.find(tok);
            require(it != num_typeref_name.end(), "unknown Numerics TypeRef");
            const auto& asm_id = num_typeref_asm.at(tok);
            require(asm_id == runtime_identity || asm_id == memory_identity ||
                    asm_id == intrinsics_identity || asm_id == linked_core_identity,
                    "unexpected assembly reference in System.Runtime.Numerics");
            return it->second;
        }
        throw metadata::ParseError{5, 0, "unexpected type token kind in Numerics"};
    }

    uint32_t add_string(bool in_core, uint32_t token) {
        const auto key = std::make_pair(in_core, token);
        const auto it = prog.string_index.find(key);
        if (it != prog.string_index.end()) return it->second;
        auto text = (in_core ? core_strings : num_strings).read_with_control_flags(token, 0, 1024);
        const uint32_t id = static_cast<uint32_t>(prog.user_strings.size());
        prog.user_strings.push_back(std::move(text));
        prog.string_index.emplace(key, id);
        return id;
    }

    TypeDesc parse_type(const Module& mod, bool in_core, const std::vector<uint8_t>& bytes,
                        size_t& pos, size_t end, uint8_t var0_stride) const {
        require(pos < end, "truncated BigInteger type signature");
        while (pos < end && (bytes[pos] == 0x1fu || bytes[pos] == 0x20u || bytes[pos] == 0x45u)) {
            const uint8_t mod_tag = bytes[pos++];
            if (mod_tag != 0x45u) (void)decode_type_def_or_ref(read_compressed(bytes, pos, end));
        }
        require(pos < end, "truncated BigInteger type signature");
        const uint8_t tag = bytes[pos++];
        switch (tag) {
        case 0x01: return {VKind::Void, 0};
        case 0x02: case 0x03: case 0x04: case 0x05: case 0x06: case 0x07: case 0x08: case 0x09:
            return {VKind::I32, 4};
        case 0x0a: case 0x0b:
            return {VKind::I64, 8};
        case 0x18: case 0x19:
            return {VKind::NativeInt, 8};
        case 0x0e: return {VKind::String, 8};
        case 0x1c: return {VKind::ObjectRef, 8};
        case 0x0f: case 0x10:
            (void)parse_type(mod, in_core, bytes, pos, end, var0_stride);
            return {VKind::Ptr, 8};
        case 0x11: {
            const uint32_t tok = decode_type_def_or_ref(read_compressed(bytes, pos, end));
            if (!in_core) {
                if (tok == prog.bigint_type) return {VKind::BigInt, 0};
                if (tok == num_bytes_mode_type) return {VKind::I32, 4};
                const auto name = resolve_num_type_name(tok);
                if (name == "System.HashCode") return {VKind::HashState, 32};
                if (name == "System.Index") return {VKind::IndexVal, 4};
                if (name == "System.Range") return {VKind::RangeVal, 8};
                if (name == "System.RuntimeTypeHandle") return {VKind::TypeHandle, 8};
            } else {
                if (tok == prog.hashcode_type) return {VKind::HashState, 32};
                if (tok == prog.index_type) return {VKind::IndexVal, 4};
                if (tok == prog.range_type) return {VKind::RangeVal, 8};
                if (tok == core_rtth_type) return {VKind::TypeHandle, 8};
            }
            throw metadata::ParseError{5, 0, "unsupported ValueType in BigInteger signature"};
        }
        case 0x12: {
            const uint32_t tok = decode_type_def_or_ref(read_compressed(bytes, pos, end));
            if (!in_core) {
                const auto name = resolve_num_type_name(tok);
                if (name == "System.Resources.ResourceManager") return {VKind::ResManager, 8};
                if (name == "System.Type") return {VKind::TypeHandle, 8};
                if (name == "System.Array") return {VKind::UIntArray, 8};
                if (name == "System.OverflowException" || name == "System.ArgumentException" ||
                    name == "System.ArgumentNullException" || name == "System.ArgumentOutOfRangeException" ||
                    name == "System.DivideByZeroException" || name == "System.Resources.MissingManifestResourceException")
                    return {VKind::Exception, 8};
            } else {
                if (tok == core_type_type) return {VKind::TypeHandle, 8};
                if (tok == core_array_type) return {VKind::UIntArray, 8};
                if (tok == core_arg_oor_type || tok == core_arg_null_type ||
                    tok == core_arg_type || tok == core_ovf_type)
                    return {VKind::Exception, 8};
            }
            throw metadata::ParseError{5, 0, "unsupported Class in BigInteger signature"};
        }
        case 0x15: {
            require(pos < end && (bytes[pos] == 0x11u || bytes[pos] == 0x12u), "invalid GenericInst");
            const uint8_t cls_tag = bytes[pos++];
            const uint32_t tok = decode_type_def_or_ref(read_compressed(bytes, pos, end));
            const uint32_t arity = read_compressed(bytes, pos, end);
            const std::string name = !in_core ? resolve_num_type_name(tok)
                                              : (tok == prog.ros_type ? "System.ReadOnlySpan`1"
                                               : tok == prog.span_type ? "System.Span`1"
                                               : tok == prog.tuple2_type ? "System.ValueTuple`2"
                                               : tok == core_array_pool_type ? "System.Buffers.ArrayPool`1"
                                               : tok == core_v128_g_type ? "System.Runtime.Intrinsics.Vector128`1"
                                               : tok == core_v256_g_type ? "System.Runtime.Intrinsics.Vector256`1"
                                               : tok == core_v512_g_type ? "System.Runtime.Intrinsics.Vector512`1"
                                               : "");
            if (cls_tag == 0x11u && (name == "System.Span`1" || name == "System.ReadOnlySpan`1") && arity == 1) {
                const size_t elem_pos = pos;
                (void)parse_type(mod, in_core, bytes, pos, end, var0_stride);
                const uint8_t eb = bytes[elem_pos];
                const uint8_t st = eb == 0x05u ? 1u : (eb == 0x09u || eb == 0x08u) ? 4u : var0_stride;
                return {VKind::Span, st};
            }
            if (cls_tag == 0x11u && name == "System.ValueTuple`2" && arity == 2) {
                const auto t0 = parse_type(mod, in_core, bytes, pos, end, var0_stride);
                const auto t1 = parse_type(mod, in_core, bytes, pos, end, var0_stride);
                if (t0.kind == VKind::BigInt && t1.kind == VKind::BigInt) return {VKind::TupleBig, 0};
                if (t0.kind == VKind::I32 && t1.kind == VKind::I32) return {VKind::TupleI32, 8};
                throw metadata::ParseError{5, 0, "unsupported ValueTuple element in BigInteger"};
            }
            if (cls_tag == 0x12u && name == "System.Buffers.ArrayPool`1" && arity == 1) {
                (void)parse_type(mod, in_core, bytes, pos, end, var0_stride);
                return {VKind::ArrayPool, 8};
            }
            if (cls_tag == 0x11u &&
                (name == "System.Runtime.Intrinsics.Vector128`1" ||
                 name == "System.Runtime.Intrinsics.Vector256`1" ||
                 name == "System.Runtime.Intrinsics.Vector512`1") && arity == 1) {
                // Unreachable SIMD local guarded by Vector*.IsHardwareAccelerated == false
                (void)parse_type(mod, in_core, bytes, pos, end, var0_stride);
                return {VKind::I64, 8};
            }
            throw metadata::ParseError{5, 0, "unsupported GenericInst in BigInteger"};
        }
        case 0x1d: {
            const size_t elem_pos = pos;
            const auto elem = parse_type(mod, in_core, bytes, pos, end, var0_stride);
            (void)elem;
            const uint8_t eb = bytes[elem_pos];
            if (eb == 0x05u) return {VKind::ByteArray, 1};
            if (eb == 0x09u || eb == 0x08u) return {VKind::UIntArray, 4};
            if (eb == 0x13u || eb == 0x1eu) return {var0_stride == 1 ? VKind::ByteArray : VKind::UIntArray, var0_stride};
            throw metadata::ParseError{5, 0, "unsupported array element in BigInteger"};
        }
        case 0x13: case 0x1e:
            (void)read_compressed(bytes, pos, end);
            return {VKind::I32, var0_stride ? var0_stride : static_cast<uint8_t>(4)};
        default:
            throw metadata::ParseError{5, 0, "unsupported signature type tag in BigInteger"};
        }
    }

    // Parse element type stride (1 for byte, 4 for int/uint) from a GenericInst TypeSpec or MethodSpec
    uint8_t extract_generic_stride(const Module& mod, uint32_t spec_tok, bool is_method_spec) const {
        const auto& t = mod.tables;
        const auto blob = is_method_spec ? t.blob(t.get(43, spec_tok & mask, 1))
                                         : t.blob(t.get(27, spec_tok & mask, 0));
        size_t pos = blob.offset;
        const size_t end = blob.offset + blob.size;
        if (is_method_spec) {
            require(pos + 3 <= end && mod.image.bytes[pos] == 0x0au && mod.image.bytes[pos + 1] == 1u,
                    "unexpected MethodSpec arity in BigInteger");
            const uint8_t et = mod.image.bytes[pos + 2];
            if (et == 0x05u) return 1;
            if (et == 0x08u || et == 0x09u) return 4;
            if (et == 0x1eu) return 4; // !!0 propagated inside ThrowIfNegative<int> -> ThrowNegative<int>
            throw metadata::ParseError{5, 0, "unsupported MethodSpec element in BigInteger"};
        }
        require(pos + 2 <= end && mod.image.bytes[pos] == 0x15u, "expected GenericInst TypeSpec");
        pos += 2;
        (void)decode_type_def_or_ref(read_compressed(mod.image.bytes, pos, end));
        const uint32_t arity = read_compressed(mod.image.bytes, pos, end);
        require(arity >= 1 && pos < end, "truncated TypeSpec");
        const uint8_t et = mod.image.bytes[pos];
        if (et == 0x05u) return 1;
        if (et == 0x08u || et == 0x09u) return 4;
        if (et == 0x11u) return 0; // ValueTuple<BigInteger, BigInteger>
        if (et == 0x13u || et == 0x1eu) return 4;
        throw metadata::ParseError{5, 0, "unsupported TypeSpec element in BigInteger"};
    }

    FieldOp resolve_field(bool in_core, uint32_t token) {
        const uint32_t tbl = token >> 24;
        const uint32_t rid = token & mask;
        if (tbl == 4) {
            const auto it = field_map.find({in_core, token});
            if (it != field_map.end()) return it->second;
            // CoreLib FieldRVA byte table (BitOperations.Log2DeBruijn)
            if (in_core && rid != 0 && rid <= core.tables.count(4) &&
                (core.tables.get(4, rid, 0) & 0x130u) == 0x130u) {
                if (prog.log2_debruijn.empty())
                    prog.log2_debruijn = metadata::read_core_byte_data(core.pe, core.tables, token, 32);
                const FieldOp op{FieldKind::RvaBytes, 0, token};
                field_map[{true, token}] = op;
                return op;
            }
            throw metadata::ParseError{5, 0, "unsupported FieldDef in BigInteger"};
        }
        require(tbl == 10, "invalid field token in BigInteger");
        const Module& mod = in_core ? core : num;
        const auto& t = mod.tables;
        require(rid != 0 && rid <= t.count(10), "invalid field MemberRef");
        const uint32_t parent = t.get(10, rid, 0);
        const auto name = t.string(t.get(10, rid, 1));
        if ((parent & 7u) == 1u && !in_core) {
            const auto tname = resolve_num_type_name(0x01000000u | (parent >> 3));
            if (tname == "System.BitConverter" && name == "IsLittleEndian")
                return {FieldKind::BitConvLittleEndian, 0, token};
        }
        if ((parent & 7u) == 4u) {
            const uint32_t spec_tok = 0x1b000000u | (parent >> 3);
            const auto blob = t.blob(t.get(27, parent >> 3, 0));
            size_t pos = blob.offset;
            const size_t end = blob.offset + blob.size;
            require(pos + 2 <= end && mod.image.bytes[pos] == 0x15u && mod.image.bytes[pos + 1] == 0x11u,
                    "invalid GenericInst field owner");
            pos += 2;
            const uint32_t owner_tok = decode_type_def_or_ref(read_compressed(mod.image.bytes, pos, end));
            const uint32_t arity = read_compressed(mod.image.bytes, pos, end);
            const std::string owner_name = !in_core ? resolve_num_type_name(owner_tok)
                                                    : (owner_tok == prog.tuple2_type ? "System.ValueTuple`2"
                                                     : owner_tok == prog.ros_type ? "System.ReadOnlySpan`1"
                                                     : owner_tok == prog.span_type ? "System.Span`1" : "");
            if (owner_name == "System.ValueTuple`2" && arity == 2) {
                (void)spec_tok;
                if (name == "Item1") return {FieldKind::TupleItem1, 0, token};
                if (name == "Item2") return {FieldKind::TupleItem2, 1, token};
            }
            if ((owner_name == "System.ReadOnlySpan`1" || owner_name == "System.Span`1") && arity == 1) {
                if (name == "_reference") return {FieldKind::SpanRef, 0, token};
                if (name == "_length") return {FieldKind::SpanLen, 1, token};
            }
        }
        throw metadata::ParseError{5, 0, "unsupported field MemberRef in BigInteger"};
    }

    CallOp make_svc(ServiceKind svc, const Method& m, uint8_t stride = 0) {
        prog.core_services[m.token] = &m;
        return {svc, {true, m.token}, stride, false, VKind::Void, false};
    }

    CallOp bind_core_method(uint32_t tok, uint32_t depth, uint8_t stride = 0,
                            bool is_ctor = false, VKind ctor_kind = VKind::Void, bool tuple_big = false) {
        bind_body({true, tok}, depth + 1);
        return {ServiceKind::None, {true, tok}, stride, is_ctor, ctor_kind, tuple_big};
    }

    // Resolve a call/callvirt/newobj inside System.Runtime.Numerics.dll or System.Private.CoreLib.dll
    CallOp resolve_call(bool in_core, uint32_t operand, uint32_t constraint, uint32_t op, uint32_t depth) {
        const Module& mod = in_core ? core : num;
        const auto& t = mod.tables;
        const uint32_t tbl = operand >> 24;
        const uint32_t rid = operand & mask;

        if (tbl == 6) {
            if (!in_core) {
                // Internal call inside System.Runtime.Numerics.dll -> ALWAYS execute real Numerics IL!
                (void)method_def(num, operand);
                const bool is_ctor = op == 0x73u;
                bind_body({false, operand}, depth + 1);
                return {ServiceKind::None, {false, operand}, 0, is_ctor,
                        is_ctor ? VKind::BigInt : VKind::Void, false};
            }
            // Internal call inside System.Private.CoreLib.dll
            const auto& m = method_def(core, operand);
            const uint32_t owner_tok = core.owners.at(operand);
            if (owner_tok == core_x86base_type || owner_tok == core_lzcnt_type) {
                if (m.name == "get_IsSupported") return make_svc(ServiceKind::HardwareFalse, m);
                return make_svc(ServiceKind::UnreachableHw, m);
            }
            if (owner_tok == core_interop_type && m.name == "GetRandomBytes")
                return make_svc(ServiceKind::InteropGetRandomBytes, m);
            if (owner_tok == core_rt_helpers_type && m.name == "GetHashCode")
                return make_svc(ServiceKind::RuntimeHelpersHashCode, m);
            if (owner_tok == core_sr_type && m.name == "GetResourceString")
                return make_svc(ServiceKind::SrGetResourceString, m);
            if (owner_tok == core_sr_type && m.name == "Format")
                return make_svc(ServiceKind::SrFormat2, m);
            if (owner_tok == core_arg_oor_type && m.name == ".ctor") {
                if (m.parameter_count == 1) return make_svc(ServiceKind::CtorArgOor1, m);
                if (m.parameter_count == 2) return make_svc(ServiceKind::CtorArgOor2, m);
                if (m.parameter_count == 3) return make_svc(ServiceKind::CtorArgOor3, m);
            }
            if (owner_tok == core_object_type && m.name == "GetHashCode" && constraint) {
                // HashCode.Add<int>: constrained. !!0 callvirt Object::GetHashCode -> Int32::GetHashCode
                return make_svc(ServiceKind::Int32GetHashCode,
                                find_core_service(core_i32_type, "GetHashCode", {0x20, 0, 8}));
            }
            if (owner_tok == prog.index_type && m.name == ".ctor") {
                return bind_core_method(operand, depth, 0, op == 0x73u, VKind::IndexVal);
            }
            if (owner_tok == prog.range_type && m.name == ".ctor") {
                return bind_core_method(operand, depth, 0, op == 0x73u, VKind::RangeVal);
            }
            // All other reachable CoreLib methods execute real CoreLib IL!
            return bind_core_method(operand, depth);
        }

        // Unwrap MethodSpec (0x2b) -> underlying MethodDef / MemberRef + element stride
        uint32_t target_tok = operand;
        uint8_t inst_stride = 0;
        if (tbl == 43) {
            require(rid != 0 && rid <= t.count(43), "invalid MethodSpec in BigInteger");
            inst_stride = extract_generic_stride(mod, operand, true);
            const uint32_t coded = t.get(43, rid, 0);
            const uint32_t mrid = coded >> 1;
            require(mrid != 0, "invalid MethodSpec target");
            target_tok = ((coded & 1u) == 0 ? 0x06000000u : 0x0a000000u) | mrid;
            if ((target_tok >> 24) == 6 && in_core) {
                const auto& m = method_def(core, target_tok);
                const uint32_t owner_tok = core.owners.at(target_tok);
                if (owner_tok == core_marshal_type && m.name == "GetReference")
                    return make_svc(ServiceKind::MemoryMarshalGetRef, m, inst_stride);
                if (owner_tok == core_marshal_type && m.name == "Write")
                    return make_svc(ServiceKind::MemoryMarshalWriteU32, m, inst_stride);
                if (owner_tok == core_unsafe_type) {
                    if (m.name == "Add") return make_svc(ServiceKind::UnsafeAdd, m, inst_stride);
                    if (m.name == "Subtract") return make_svc(ServiceKind::UnsafeSubtract, m, inst_stride);
                    if (m.name == "ByteOffset") return make_svc(ServiceKind::UnsafeByteOffset, m, inst_stride);
                    if (m.name == "IsAddressLessThan") return make_svc(ServiceKind::UnsafeIsAddrLessThan, m, inst_stride);
                    if (m.name == "ReadUnaligned") return make_svc(ServiceKind::UnsafeReadUnaligned, m, inst_stride);
                }
                if (owner_tok == core_arg_oor_type && m.name == "ThrowNegative")
                    return bind_core_method(target_tok, depth, inst_stride);
                throw metadata::ParseError{5, 0, "unsupported CoreLib MethodSpec in BigInteger"};
            }
        }

        // Now target_tok MUST be a MemberRef (0x0a)
        require((target_tok >> 24) == 10, "expected MemberRef in BigInteger call");
        const uint32_t mrid = target_tok & mask;
        require(mrid != 0 && mrid <= t.count(10), "MemberRef out of range");
        const uint32_t parent = t.get(10, mrid, 0);
        const auto mname = t.string(t.get(10, mrid, 1));
        const uint32_t sig_idx = t.get(10, mrid, 2);

        // Determine parent type name + optional TypeSpec element stride
        std::string owner_name;
        uint8_t owner_stride = inst_stride;
        bool tuple_is_big = false;
        if ((parent & 7u) == 1u) {
            require(!in_core, "unexpected CoreLib TypeRef MemberRef");
            owner_name = resolve_num_type_name(0x01000000u | (parent >> 3));
        } else if ((parent & 7u) == 4u) {
            const uint32_t ts_rid = parent >> 3;
            const auto blob = t.blob(t.get(27, ts_rid, 0));
            size_t pos = blob.offset;
            const size_t end = blob.offset + blob.size;
            require(pos + 2 <= end && mod.image.bytes[pos] == 0x15u, "expected GenericInst parent");
            pos += 2;
            const uint32_t def_tok = decode_type_def_or_ref(read_compressed(mod.image.bytes, pos, end));
            const uint32_t arity = read_compressed(mod.image.bytes, pos, end);
            if (!in_core) {
                owner_name = resolve_num_type_name(def_tok);
            } else {
                if (def_tok == prog.ros_type) owner_name = "System.ReadOnlySpan`1";
                else if (def_tok == prog.span_type) owner_name = "System.Span`1";
                else if (def_tok == prog.tuple2_type) owner_name = "System.ValueTuple`2";
                else if (def_tok == core_array_pool_type) owner_name = "System.Buffers.ArrayPool`1";
                else if (def_tok == req_type(core_type_by_name, "System.Numerics.INumberBase`1"))
                    owner_name = "System.Numerics.INumberBase`1";
                else throw metadata::ParseError{5, 0, "unsupported CoreLib GenericInst call owner"};
            }
            if (owner_name == "System.ValueTuple`2" && arity == 2) {
                if (pos < end && mod.image.bytes[pos] == 0x11u) tuple_is_big = true;
                else owner_stride = 4;
            } else if (owner_name != "System.Numerics.INumberBase`1") {
                owner_stride = extract_generic_stride(mod, 0x1b000000u | ts_rid, false);
            }
        } else {
            throw metadata::ParseError{5, 0, "unsupported MemberRef parent in BigInteger"};
        }

        // Dispatch by canonical (owner_name, mname) into CoreLib real IL or audited service!
        if (owner_name == "System.Numerics.INumberBase`1" && mname == "IsNegative" && constraint) {
            return make_svc(ServiceKind::Int32IsNegative,
                            find_core_service(core_i32_type, "IsNegative", {0, 1, 2, 8}));
        }
        if (owner_name == "System.Runtime.Intrinsics.Vector512" ||
            owner_name == "System.Runtime.Intrinsics.Vector256" ||
            owner_name == "System.Runtime.Intrinsics.Vector128") {
            const uint32_t vt = owner_name.back() == '2' ? core_v512_type
                              : owner_name.back() == '6' ? core_v256_type : core_v128_type;
            if (mname == "get_IsHardwareAccelerated")
                return make_svc(ServiceKind::HardwareFalse, find_core_service(vt, "get_IsHardwareAccelerated", {0, 0, 2}));
            // LoadUnsafe / StoreUnsafe (unreachable when IsHardwareAccelerated == false)
            const auto& m = find_core_service(vt, mname,
                mname == "LoadUnsafe"
                    ? std::vector<uint32_t>{0x10, 1, 2, 0x15, 0x11, UINT32_MAX, 1, 0x1e, 0, 0x10, 0x1e, 0, 0x19}
                    : std::vector<uint32_t>{0x10, 1, 3, 1, 0x15, 0x11, UINT32_MAX, 1, 0x1e, 0, 0x10, 0x1e, 0, 0x19});
            return make_svc(ServiceKind::UnreachableHw, m);
        }
        if (owner_name == "System.Runtime.Intrinsics.Vector512`1" ||
            owner_name == "System.Runtime.Intrinsics.Vector256`1" ||
            owner_name == "System.Runtime.Intrinsics.Vector128`1") {
            const uint32_t vt = owner_name[33] == '5' ? core_v512_g_type
                              : owner_name[33] == '2' ? core_v256_g_type : core_v128_g_type;
            const auto& m = find_core_service(vt, mname,
                mname == "get_Count" ? std::vector<uint32_t>{0, 0, 8}
                                     : std::vector<uint32_t>{0, 1, 0x15, 0x11, vt, 1, 0x13, 0, 0x15, 0x11, vt, 1, 0x13, 0});
            return make_svc(ServiceKind::UnreachableHw, m);
        }
        if (owner_name == "System.Environment" && mname == "get_Is64BitProcess")
            return make_svc(ServiceKind::Is64BitProcess, find_core_service(core_env_type, "get_Is64BitProcess", {0, 0, 2}));
        if (owner_name == "System.Type" && mname == "GetTypeFromHandle")
            return make_svc(ServiceKind::TypeGetFromHandle,
                            find_core_service(core_type_type, "GetTypeFromHandle", {0, 1, 0x12, core_type_type, 0x11, core_rtth_type}));
        if (owner_name == "System.Resources.ResourceManager") {
            if (mname == ".ctor")
                return make_svc(ServiceKind::ResManagerCtor,
                                find_core_service(core_resmgr_type, ".ctor", {0x20, 1, 1, 0x12, core_type_type}));
            if (mname == "GetString")
                return make_svc(ServiceKind::ResManagerGetString,
                                find_core_service(core_resmgr_type, "GetString", {0x20, 1, 0x0e, 0x0e}));
        }
        if (owner_name == "System.OverflowException" && mname == ".ctor") {
            const auto b = mod.tables.blob(sig_idx);
            const uint8_t arity = mod.image.bytes[b.offset + 1];
            if (arity == 0) return make_svc(ServiceKind::CtorOverflow0, find_core_service(core_ovf_type, ".ctor", {0x20, 0, 1}));
            return make_svc(ServiceKind::CtorOverflow1, find_core_service(core_ovf_type, ".ctor", {0x20, 1, 1, 0x0e}));
        }
        if (owner_name == "System.ArgumentException" && mname == ".ctor")
            return make_svc(ServiceKind::CtorArg2, find_core_service(core_arg_type, ".ctor", {0x20, 2, 1, 0x0e, 0x0e}));
        if (owner_name == "System.ArgumentNullException" && mname == ".ctor")
            return make_svc(ServiceKind::CtorArgNull1, find_core_service(core_arg_null_type, ".ctor", {0x20, 1, 1, 0x0e}));
        if (owner_name == "System.ArgumentOutOfRangeException" && mname == "ThrowIfNegative")
            return bind_core_method(find_method(core, core_arg_oor_type, "ThrowIfNegative",
                                                {0x10, 1, 2, 1, 0x1e, 0, 0x0e}).token, depth, 4);
        if (owner_name == "System.Array") {
            if (mname == "get_MaxLength")
                return bind_core_method(find_method(core, core_array_type, "get_MaxLength", {0, 0, 8}).token, depth);
            if (mname == "Empty")
                return make_svc(ServiceKind::ArrayEmptyByte,
                                find_core_service(core_array_type, "Empty", {0x10, 1, 0, 0x1d, 0x1e, 0}), 1);
            if (mname == "Copy")
                return make_svc(ServiceKind::ArrayCopy,
                                find_core_service(core_array_type, "Copy", {0, 3, 1, 0x12, core_array_type, 0x12, core_array_type, 8}));
        }
        if (owner_name == "System.Math") {
            if (mname == "Min") return bind_core_method(find_method(core, core_math_type, "Min", {0, 2, 8, 8, 8}).token, depth);
            if (mname == "Max") return bind_core_method(find_method(core, core_math_type, "Max", {0, 2, 8, 8, 8}).token, depth);
            if (mname == "DivRem") {
                const auto b = mod.tables.blob(sig_idx);
                const uint8_t arity = mod.image.bytes[b.offset + 1];
                if (arity == 3)
                    return bind_core_method(find_method(core, core_math_type, "DivRem", {0, 3, 8, 8, 8, 0x10, 8}).token, depth);
                return bind_core_method(find_method(core, core_math_type, "DivRem",
                                                    {0, 2, 0x15, 0x11, prog.tuple2_type, 2, 8, 8, 8, 8}).token, depth);
            }
        }
        if (owner_name == "System.Int64" && mname == "CompareTo")
            return bind_core_method(find_method(core, core_i64_type, "CompareTo", {0x20, 1, 8, 0x0a}).token, depth);
        if (owner_name == "System.UInt64" && mname == "CompareTo")
            return bind_core_method(find_method(core, core_u64_type, "CompareTo", {0x20, 1, 8, 0x0b}).token, depth);
        if (owner_name == "System.Numerics.BitOperations") {
            if (mname == "LeadingZeroCount")
                return bind_core_method(find_method(core, core_bitops_type, "LeadingZeroCount", {0, 1, 8, 9}).token, depth);
            if (mname == "RoundUpToPowerOf2")
                return bind_core_method(find_method(core, core_bitops_type, "RoundUpToPowerOf2", {0, 1, 9, 9}).token, depth);
            if (mname == "IsPow2") {
                const auto b = mod.tables.blob(sig_idx);
                const uint8_t p0 = mod.image.bytes[b.offset + 3];
                return bind_core_method(find_method(core, core_bitops_type, "IsPow2", {0, 1, 2, p0}).token, depth);
            }
        }
        if (owner_name == "System.HashCode") {
            if (mname == "AddBytes")
                return bind_core_method(find_method(core, prog.hashcode_type, "AddBytes",
                                                    {0x20, 1, 1, 0x15, 0x11, prog.ros_type, 1, 5}).token, depth, 1);
            if (mname == "Add")
                return bind_core_method(find_method(core, prog.hashcode_type, "Add",
                                                    {0x30, 1, 1, 1, 0x1e, 0}).token, depth, 4);
            if (mname == "ToHashCode")
                return bind_core_method(find_method(core, prog.hashcode_type, "ToHashCode", {0x20, 0, 8}).token, depth);
        }
        if (owner_name == "System.Index" && mname == ".ctor")
            return bind_core_method(find_method(core, prog.index_type, ".ctor", {0x20, 2, 1, 8, 2}).token,
                                    depth, 0, op == 0x73u, VKind::IndexVal);
        if (owner_name == "System.Range" && mname == "EndAt")
            return bind_core_method(find_method(core, prog.range_type, "EndAt",
                                                {0, 1, 0x11, prog.range_type, 0x11, prog.index_type}).token, depth);
        if (owner_name == "System.ValueTuple`2" && mname == ".ctor")
            return bind_core_method(find_method(core, prog.tuple2_type, ".ctor",
                                                {0x20, 2, 1, 0x13, 0, 0x13, 1}).token,
                                    depth, 0, op == 0x73u,
                                    tuple_is_big ? VKind::TupleBig : VKind::TupleI32, tuple_is_big);
        if (owner_name == "System.Buffers.Binary.BinaryPrimitives") {
            if (mname == "WriteUInt32BigEndian")
                return bind_core_method(find_method(core, core_binprim_type, "WriteUInt32BigEndian",
                                                    {0, 2, 1, 0x15, 0x11, prog.span_type, 1, 5, 9}).token, depth);
            if (mname == "WriteUInt32LittleEndian")
                return bind_core_method(find_method(core, core_binprim_type, "WriteUInt32LittleEndian",
                                                    {0, 2, 1, 0x15, 0x11, prog.span_type, 1, 5, 9}).token, depth);
            if (mname == "ReverseEndianness")
                return make_svc(ServiceKind::BinPrimRevSpanU32,
                                find_core_service(core_binprim_type, "ReverseEndianness",
                                                  {0, 2, 1, 0x15, 0x11, prog.ros_type, 1, 9,
                                                   0x15, 0x11, prog.span_type, 1, 9}), 4);
        }
        if (owner_name == "System.Buffers.ArrayPool`1") {
            if (mname == "get_Shared")
                return make_svc(ServiceKind::ArrayPoolShared,
                                find_core_service(core_array_pool_type, "get_Shared",
                                                  {0, 0, 0x15, 0x12, core_array_pool_type, 1, 0x13, 0}), 4);
            if (mname == "Rent")
                return make_svc(ServiceKind::ArrayPoolRent,
                                find_core_service(core_array_pool_type, "Rent", {0x20, 1, 0x1d, 0x13, 0, 8}), 4);
            if (mname == "Return")
                return make_svc(ServiceKind::ArrayPoolReturn,
                                find_core_service(core_array_pool_type, "Return", {0x20, 2, 1, 0x1d, 0x13, 0, 2}), 4);
        }
        if (owner_name == "System.Runtime.InteropServices.MemoryMarshal") {
            if (mname == "GetReference") {
                const auto b = mod.tables.blob(sig_idx);
                // Span or ReadOnlySpan overload: 10 01 01 10 1E 00 15 11 <TypeDefOrRef> 01 1E 00
                size_t sp = b.offset + 8;
                const uint32_t span_tok = decode_type_def_or_ref(read_compressed(mod.image.bytes, sp, b.offset + b.size));
                const bool is_ros = in_core ? (span_tok == prog.ros_type)
                                            : (resolve_num_type_name(span_tok) == "System.ReadOnlySpan`1");
                const uint32_t st = is_ros ? prog.ros_type : prog.span_type;
                return make_svc(ServiceKind::MemoryMarshalGetRef,
                                find_core_service(core_marshal_type, "GetReference",
                                                  {0x10, 1, 1, 0x10, 0x1e, 0, 0x15, 0x11, st, 1, 0x1e, 0}),
                                owner_stride);
            }
            if (mname == "AsBytes")
                return make_svc(ServiceKind::MemoryMarshalAsBytes,
                                find_core_service(core_marshal_type, "AsBytes",
                                                  {0x10, 1, 1, 0x15, 0x11, prog.span_type, 1, 5,
                                                   0x15, 0x11, prog.span_type, 1, 0x1e, 0}), 4);
        }
        if (owner_name == "System.Runtime.CompilerServices.Unsafe" && mname == "Add") {
            return make_svc(ServiceKind::UnsafeAdd,
                            find_core_service(core_unsafe_type, "Add",
                                              {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 8}), owner_stride);
        }
        if (owner_name == "System.Span`1" || owner_name == "System.ReadOnlySpan`1") {
            const uint32_t st = owner_name == "System.Span`1" ? prog.span_type : prog.ros_type;
            if (mname == ".ctor") {
                const auto b = mod.tables.blob(sig_idx);
                const uint8_t arity = mod.image.bytes[b.offset + 1];
                if (arity == 2)
                    return make_svc(ServiceKind::SpanCtorPtr,
                                    find_core_service(st, ".ctor", {0x20, 2, 1, 0x0f, 1, 8}), owner_stride);
                if (mod.image.bytes[b.offset + 3] == 0x1du)
                    return make_svc(ServiceKind::SpanCtorArray,
                                    find_core_service(st, ".ctor", {0x20, 1, 1, 0x1d, 0x13, 0}), owner_stride);
                return make_svc(ServiceKind::SpanCtorRef,
                                find_core_service(st, ".ctor", {0x20, 1, 1, 0x10, 0x13, 0}), owner_stride);
            }
            if (mname == "op_Implicit") {
                const auto b = mod.tables.blob(sig_idx);
                const uint8_t last = mod.image.bytes[b.offset + b.size - 3];
                if (last == 0x1du)
                    return make_svc(ServiceKind::SpanCtorArray,
                                    find_core_service(st, "op_Implicit",
                                                      {0, 1, 0x15, 0x11, st, 1, 0x13, 0, 0x1d, 0x13, 0}), owner_stride);
                return make_svc(ServiceKind::SpanFromSpan,
                                find_core_service(prog.span_type, "op_Implicit",
                                                  {0, 1, 0x15, 0x11, prog.ros_type, 1, 0x13, 0,
                                                   0x15, 0x11, prog.span_type, 1, 0x13, 0}), owner_stride);
            }
            if (mname == "get_Length")
                return make_svc(ServiceKind::SpanGetLength, find_core_service(st, "get_Length", {0x20, 0, 8}), owner_stride);
            if (mname == "get_IsEmpty")
                return make_svc(ServiceKind::SpanGetIsEmpty, find_core_service(st, "get_IsEmpty", {0x20, 0, 2}), owner_stride);
            if (mname == "get_Item") {
                if (st == prog.ros_type)
                    return make_svc(ServiceKind::SpanGetItem,
                                    find_core_service(st, "get_Item", {0x20, 1, 0x1f, core_in_attr_type, 0x10, 0x13, 0, 8}),
                                    owner_stride);
                return make_svc(ServiceKind::SpanGetItem,
                                find_core_service(st, "get_Item", {0x20, 1, 0x10, 0x13, 0, 8}), owner_stride);
            }
            if (mname == "Slice") {
                const auto b = mod.tables.blob(sig_idx);
                const uint8_t arity = mod.image.bytes[b.offset + 1];
                if (arity == 1)
                    return make_svc(ServiceKind::SpanSlice1,
                                    find_core_service(st, "Slice", {0x20, 1, 0x15, 0x11, st, 1, 0x13, 0, 8}), owner_stride);
                return make_svc(ServiceKind::SpanSlice2,
                                find_core_service(st, "Slice", {0x20, 2, 0x15, 0x11, st, 1, 0x13, 0, 8, 8}), owner_stride);
            }
            if (mname == "Clear")
                return make_svc(ServiceKind::SpanClear, find_core_service(st, "Clear", {0x20, 0, 1}), owner_stride);
            if (mname == "Fill")
                return make_svc(ServiceKind::SpanFill, find_core_service(st, "Fill", {0x20, 1, 1, 0x13, 0}), owner_stride);
            if (mname == "CopyTo")
                return make_svc(ServiceKind::SpanCopyTo,
                                find_core_service(st, "CopyTo", {0x20, 1, 1, 0x15, 0x11, prog.span_type, 1, 0x13, 0}),
                                owner_stride);
            if (mname == "ToArray")
                return make_svc(ServiceKind::SpanToArray,
                                find_core_service(st, "ToArray", {0x20, 0, 0x1d, 0x13, 0}), owner_stride);
            if (mname == "op_Equality")
                return make_svc(ServiceKind::SpanOpEquality,
                                find_core_service(st, "op_Equality",
                                                  {0, 2, 2, 0x15, 0x11, st, 1, 0x13, 0, 0x15, 0x11, st, 1, 0x13, 0}),
                                owner_stride);
        }
        if (owner_name == "System.MemoryExtensions") {
            if (mname == "AsSpan") {
                const auto b = mod.tables.blob(sig_idx);
                const uint8_t arity = mod.image.bytes[b.offset + 2];
                if (arity == 1)
                    return make_svc(ServiceKind::MemExtAsSpan1,
                                    find_core_service(core_memext_type, "AsSpan",
                                                      {0x10, 1, 1, 0x15, 0x11, prog.span_type, 1, 0x1e, 0, 0x1d, 0x1e, 0}),
                                    owner_stride);
                if (arity == 3)
                    return make_svc(ServiceKind::MemExtAsSpan3,
                                    find_core_service(core_memext_type, "AsSpan",
                                                      {0x10, 1, 3, 0x15, 0x11, prog.span_type, 1, 0x1e, 0, 0x1d, 0x1e, 0, 8, 8}),
                                    owner_stride);
                // AsSpan(T[], Range): also bind Range.GetOffsetAndLength so we run real CoreLib IL for Range!
                bind_body({true, prog.range_get_offset_len}, depth + 1);
                return make_svc(ServiceKind::MemExtAsSpanRange,
                                find_core_service(core_memext_type, "AsSpan",
                                                  {0x10, 1, 2, 0x15, 0x11, prog.span_type, 1, 0x1e, 0,
                                                   0x1d, 0x1e, 0, 0x11, prog.range_type}), owner_stride);
            }
            if (mname == "CopyTo")
                return make_svc(ServiceKind::MemExtCopyTo,
                                find_core_service(core_memext_type, "CopyTo",
                                                  {0x10, 1, 2, 1, 0x1d, 0x1e, 0, 0x15, 0x11, prog.span_type, 1, 0x1e, 0}),
                                owner_stride);
            if (mname == "Reverse")
                return make_svc(ServiceKind::MemExtReverseByte,
                                find_core_service(core_memext_type, "Reverse",
                                                  {0x10, 1, 1, 1, 0x15, 0x11, prog.span_type, 1, 0x1e, 0}), 1);
            if (mname == "SequenceEqual")
                return make_svc(ServiceKind::MemExtSeqEqualU32,
                                find_core_service(core_memext_type, "SequenceEqual",
                                                  {0x10, 1, 2, 2, 0x15, 0x11, prog.ros_type, 1, 0x1e, 0,
                                                   0x15, 0x11, prog.ros_type, 1, 0x1e, 0}), 4);
            if (mname == "ContainsAnyExcept")
                return make_svc(ServiceKind::MemExtContainsExceptU32,
                                find_core_service(core_memext_type, "ContainsAnyExcept",
                                                  {0x10, 1, 2, 2, 0x15, 0x11, prog.ros_type, 1, 0x1e, 0, 0x1e, 0}), 4);
            if (mname == "IndexOfAnyExcept")
                return make_svc(ServiceKind::MemExtIndexExceptU32,
                                find_core_service(core_memext_type, "IndexOfAnyExcept",
                                                  {0x10, 1, 2, 8, 0x15, 0x11, prog.ros_type, 1, 0x1e, 0, 0x1e, 0}), 4);
            if (mname == "LastIndexOfAnyExcept")
                return make_svc(ServiceKind::MemExtLastExceptU32,
                                find_core_service(core_memext_type, "LastIndexOfAnyExcept",
                                                  {0x10, 1, 2, 8, 0x15, 0x11, prog.ros_type, 1, 0x1e, 0, 0x1e, 0}), 4);
            if (mname == "TrimStart")
                return make_svc(ServiceKind::MemExtTrimStartU32,
                                find_core_service(core_memext_type, "TrimStart",
                                                  {0x10, 1, 2, 0x15, 0x11, prog.span_type, 1, 0x1e, 0,
                                                   0x15, 0x11, prog.span_type, 1, 0x1e, 0, 0x1e, 0}), 4);
        }
        throw metadata::ParseError{5, 0, "unsupported external call in BigInteger graph"};
    }

    void bind_body(BodyKey key, uint32_t depth) {
        if (prog.bodies.count(key)) return;
        require(depth <= max_depth, "BigInteger call graph depth limit");
        const Module& mod = key.in_core ? core : num;
        const Method& m = method_def(mod, key.token);
        require(m.rva != 0 && m.il_size != 0 && m.il_size <= max_il_size &&
                m.max_stack <= max_stack_depth, "invalid method body in BigInteger graph");

        auto [it, inserted] = prog.bodies.emplace(key, Body{});
        (void)inserted;
        Body& body = it->second;
        body.in_core = key.in_core;
        body.fn.method = &m;
        body.fn.origin = &mod.image;
        body.fn.owner = mod.owners.at(key.token);
        decode(mod, body.fn);
        if (m.has_sections) decode_handlers(mod, body.fn);

        // Parse method signature -> args & result
        const auto sig = mod.tables.blob(mod.tables.get(6, key.token & mask, 4));
        size_t pos = sig.offset;
        const size_t end = sig.offset + sig.size;
        require(pos + 2 <= end, "truncated method signature");
        const uint8_t cc = mod.image.bytes[pos++];
        const bool has_this = (cc & 0x20u) != 0;
        if (cc & 0x10u) (void)read_compressed(mod.image.bytes, pos, end); // generic arity
        const uint32_t param_count = read_compressed(mod.image.bytes, pos, end);
        body.result = parse_type(mod, key.in_core, mod.image.bytes, pos, end, 4);
        if (has_this) body.args.push_back({VKind::Ptr, 8});
        for (uint32_t i = 0; i < param_count; ++i)
            body.args.push_back(parse_type(mod, key.in_core, mod.image.bytes, pos, end, 4));
        require(pos == end, "trailing method signature bytes");

        // Parse locals signature if present
        if (m.local_signature) {
            require((m.local_signature >> 24) == 0x11u, "invalid local signature token");
            const auto lblob = mod.tables.blob(mod.tables.get(17, m.local_signature & mask, 0));
            size_t lp = lblob.offset;
            const size_t le = lblob.offset + lblob.size;
            require(lp < le && mod.image.bytes[lp++] == 0x07u, "invalid local signature header");
            const uint32_t lcount = read_compressed(mod.image.bytes, lp, le);
            require(lcount <= max_locals_count, "BigInteger local count limit");
            body.locals.reserve(lcount);
            for (uint32_t i = 0; i < lcount; ++i)
                body.locals.push_back(parse_type(mod, key.in_core, mod.image.bytes, lp, le, 4));
            require(lp == le, "trailing local signature bytes");
        }

        // Decode exception handling clauses (Finally / Catch)
        for (const auto& h : body.fn.handlers) {
            require(h.filter == UINT32_MAX && !h.fault, "unsupported EH clause kind in BigInteger");
            const uint32_t flags = h.catch_type != 0 ? 0u : 2u;
            require(h.begin < h.end && h.handler < h.handler_end, "malformed EH offsets in BigInteger");
            body.handlers.push_back({flags, h.begin, h.end, h.handler, h.handler_end});
        }

        body.ops.resize(body.fn.code.size());
        for (size_t i = 0; i < body.fn.code.size(); ++i) {
            const auto& ins = body.fn.code[i];
            auto& op = body.ops[i];
            switch (ins.op) {
            case 0x00:
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: case 0x0f: case 0x10:
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x0a: case 0x0b: case 0x0c: case 0x0d:
            case 0x11: case 0x12: case 0x13:
            case 0x14: case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b:
            case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20: case 0x21:
            case 0x25: case 0x26: case 0x2a:
            case 0x2b: case 0x2c: case 0x2d: case 0x2e: case 0x2f: case 0x30: case 0x31: case 0x32:
            case 0x33: case 0x34: case 0x35: case 0x36: case 0x37: case 0x38: case 0x39: case 0x3a:
            case 0x3b: case 0x3c: case 0x3d: case 0x3e: case 0x3f: case 0x40: case 0x41: case 0x42:
            case 0x43: case 0x44: case 0x45:
            case 0x47: case 0x4a: case 0x4b: case 0x4c:
            case 0x52: case 0x54: case 0x55:
            case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5c: case 0x5d: case 0x5e:
            case 0x5f: case 0x60: case 0x61: case 0x62: case 0x63: case 0x64: case 0x65: case 0x66:
            case 0x67: case 0x69: case 0x6a: case 0x6d: case 0x6e:
            case 0x7a:
            case 0x8e: case 0x91: case 0x94: case 0x95: case 0x9c: case 0x9e:
            case 0xd2: case 0xd3: case 0xd6: case 0xd8: case 0xda: case 0xdc: case 0xdd: case 0xde: case 0xe0:
            case 0xfe01: case 0xfe02: case 0xfe03: case 0xfe04: case 0xfe05: case 0xfe0f:
                break;
            case 0x72:
                op.string_id = add_string(key.in_core, ins.operand);
                break;
            case 0xd0:
                require(!key.in_core && ins.operand == prog.sr_resource_type,
                        "unsupported ldtoken in BigInteger");
                op.type_token = ins.operand;
                break;
            case 0x7b: case 0x7c: case 0x7d: case 0x7e: case 0x7f: case 0x80:
                op.field = resolve_field(key.in_core, ins.operand);
                break;
            case 0x71: case 0x81: case 0xfe15: {
                // ldobj / stobj / initobj
                const uint32_t tt = ins.operand;
                const uint32_t ttbl = tt >> 24;
                if (!key.in_core) {
                    if (tt == prog.bigint_type) op.type_kind = VKind::BigInt;
                    else if (ttbl == 1 && resolve_num_type_name(tt) == "System.HashCode")
                        op.type_kind = VKind::HashState;
                    else if (ttbl == 27) {
                        op.type_kind = VKind::Span;
                        op.type_stride = extract_generic_stride(num, tt, false);
                    } else throw metadata::ParseError{5, 0, "unsupported value type op in Numerics"};
                } else {
                    if (ttbl == 27) {
                        // initobj/ldobj !!0 in HashCode.Add<int>
                        op.type_kind = VKind::I32;
                    } else if (tt == prog.hashcode_type) op.type_kind = VKind::HashState;
                    else if (tt == prog.index_type) op.type_kind = VKind::IndexVal;
                    else if (tt == prog.range_type) op.type_kind = VKind::RangeVal;
                    else throw metadata::ParseError{5, 0, "unsupported value type op in CoreLib BigInteger"};
                }
                op.type_token = tt;
                break;
            }
            case 0x8c: // box !!0 (int32 in HashCode.Add<int> or ArgumentOutOfRangeException.ThrowNegative<int>)
                require(key.in_core, "unexpected box in Numerics");
                op.type_kind = VKind::BoxedI32;
                break;
            case 0x75: case 0xa5: // isinst / unbox.any BigInteger
                require(!key.in_core && ins.operand == prog.bigint_type,
                        "unsupported isinst/unbox.any target in BigInteger");
                op.type_kind = VKind::BigInt;
                break;
            case 0x8d: { // newarr UInt32 or Byte
                if (!key.in_core) {
                    const auto tn = resolve_num_type_name(ins.operand);
                    if (tn == "System.UInt32") { op.type_kind = VKind::UIntArray; op.type_stride = 4; }
                    else if (tn == "System.Byte") { op.type_kind = VKind::ByteArray; op.type_stride = 1; }
                    else throw metadata::ParseError{5, 0, "unsupported newarr element in Numerics"};
                } else {
                    throw metadata::ParseError{5, 0, "unexpected newarr in CoreLib BigInteger"};
                }
                break;
            }
            case 0x28: case 0x6f: case 0x73:
                op.call = resolve_call(key.in_core, ins.operand, ins.constraint, ins.op, depth);
                break;
            default:
                throw metadata::ParseError{5, 0, "unsupported IL opcode in BigInteger graph"};
            }
        }
    }

    size_t reachable_bytes(BodyKey root) const {
        std::set<BodyKey> seen;
        std::vector<BodyKey> work{root};
        size_t total = 0;
        while (!work.empty()) {
            const BodyKey k = work.back();
            work.pop_back();
            if (!seen.insert(k).second) continue;
            const auto it = prog.bodies.find(k);
            if (it == prog.bodies.end()) continue;
            total += it->second.fn.method->il_size;
            for (const auto& op : it->second.ops) {
                if (op.call.service == ServiceKind::None && op.call.target.token != 0)
                    work.push_back(op.call.target);
            }
        }
        return total;
    }

    // Build expected Numerics signature pattern for a big_integer::Member
    std::vector<uint32_t> member_sig_pattern(const big_integer::Member& m) const {
        std::vector<uint32_t> pat;
        pat.push_back(m.instance ? 0x20u : 0x00u);
        pat.push_back(static_cast<uint32_t>(m.args.size()));
        auto emit_code = [&](char c) {
            switch (c) {
            case 'v': pat.push_back(0x01u); break;
            case 'b': pat.push_back(0x02u); break;
            case 'c': pat.push_back(0x03u); break;
            case 'x': pat.push_back(0x04u); break;
            case 'y': pat.push_back(0x05u); break;
            case 'h': pat.push_back(0x06u); break;
            case 'H': pat.push_back(0x07u); break;
            case 'i': pat.push_back(0x08u); break;
            case 'u': pat.push_back(0x09u); break;
            case 'l': pat.push_back(0x0au); break;
            case 'q': pat.push_back(0x0bu); break;
            case 'n': pat.push_back(0x18u); break;
            case 'U': pat.push_back(0x19u); break;
            case 'o': pat.push_back(0x1cu); break;
            case 'a': pat.push_back(0x1du); pat.push_back(0x05u); break;
            case 'B': pat.push_back(0x11u); pat.push_back(prog.bigint_type); break;
            case '&': pat.push_back(0x10u); pat.push_back(0x11u); pat.push_back(prog.bigint_type); break;
            case '!': pat.push_back(0x10u); pat.push_back(0x08u); break;
            case 'r': case 'w': {
                pat.push_back(0x15u); pat.push_back(0x11u); pat.push_back(UINT32_MAX);
                pat.push_back(1u); pat.push_back(0x05u);
                break;
            }
            case 'P': {
                pat.push_back(0x15u); pat.push_back(0x11u); pat.push_back(UINT32_MAX);
                pat.push_back(2u);
                pat.push_back(0x11u); pat.push_back(prog.bigint_type);
                pat.push_back(0x11u); pat.push_back(prog.bigint_type);
                break;
            }
            default: throw metadata::ParseError{5, 0, "unsupported BigInteger signature code"};
            }
        };
        emit_code(m.result);
        for (char c : m.args) emit_code(c);
        return pat;
    }

    void bind_all() {
        index_types(num, num_type_by_name);
        index_types(core, core_type_by_name);
        index_num_typerefs();

        // Authenticate System.Runtime.Numerics types
        prog.bigint_type = req_type(num_type_by_name, "System.Numerics.BigInteger");
        prog.sr_resource_type = req_type(num_type_by_name, "FxResources.System.Runtime.Numerics.SR");
        num_sr_type = req_type(num_type_by_name, "System.SR");
        num_throw_helper = req_type(num_type_by_name, "System.ThrowHelper");
        num_calc_type = req_type(num_type_by_name, "System.Numerics.BigIntegerCalculator");
        num_helpers_type = req_type(num_type_by_name, "System.Numerics.NumericsHelpers");
        num_bytes_mode_type = req_type(num_type_by_name, "System.Numerics.BigInteger+GetBytesMode");

        // Authenticate System.Private.CoreLib types
        prog.hashcode_type = req_type(core_type_by_name, "System.HashCode");
        prog.index_type = req_type(core_type_by_name, "System.Index");
        prog.range_type = req_type(core_type_by_name, "System.Range");
        prog.tuple2_type = req_type(core_type_by_name, "System.ValueTuple`2");
        prog.ros_type = req_type(core_type_by_name, "System.ReadOnlySpan`1");
        prog.span_type = req_type(core_type_by_name, "System.Span`1");
        core_bitops_type = req_type(core_type_by_name, "System.Numerics.BitOperations");
        core_math_type = req_type(core_type_by_name, "System.Math");
        core_i32_type = req_type(core_type_by_name, "System.Int32");
        core_i64_type = req_type(core_type_by_name, "System.Int64");
        core_u64_type = req_type(core_type_by_name, "System.UInt64");
        core_array_type = req_type(core_type_by_name, "System.Array");
        core_env_type = req_type(core_type_by_name, "System.Environment");
        core_arg_oor_type = req_type(core_type_by_name, "System.ArgumentOutOfRangeException");
        core_arg_null_type = req_type(core_type_by_name, "System.ArgumentNullException");
        core_arg_type = req_type(core_type_by_name, "System.ArgumentException");
        core_ovf_type = req_type(core_type_by_name, "System.OverflowException");
        core_binprim_type = req_type(core_type_by_name, "System.Buffers.Binary.BinaryPrimitives");
        core_memext_type = req_type(core_type_by_name, "System.MemoryExtensions");
        core_marshal_type = req_type(core_type_by_name, "System.Runtime.InteropServices.MemoryMarshal");
        core_unsafe_type = req_type(core_type_by_name, "System.Runtime.CompilerServices.Unsafe");
        core_rt_helpers_type = req_type(core_type_by_name, "System.Runtime.CompilerServices.RuntimeHelpers");
        core_array_pool_type = req_type(core_type_by_name, "System.Buffers.ArrayPool`1");
        core_sr_type = req_type(core_type_by_name, "System.SR");
        core_interop_type = req_type(core_type_by_name, "Interop");
        core_type_type = req_type(core_type_by_name, "System.Type");
        core_resmgr_type = req_type(core_type_by_name, "System.Resources.ResourceManager");
        core_object_type = req_type(core_type_by_name, "System.Object");
        core_x86base_type = req_type(core_type_by_name, "System.Runtime.Intrinsics.X86.X86Base");
        core_lzcnt_type = req_type(core_type_by_name, "System.Runtime.Intrinsics.X86.Lzcnt");
        core_v128_type = req_type(core_type_by_name, "System.Runtime.Intrinsics.Vector128");
        core_v256_type = req_type(core_type_by_name, "System.Runtime.Intrinsics.Vector256");
        core_v512_type = req_type(core_type_by_name, "System.Runtime.Intrinsics.Vector512");
        core_v128_g_type = req_type(core_type_by_name, "System.Runtime.Intrinsics.Vector128`1");
        core_v256_g_type = req_type(core_type_by_name, "System.Runtime.Intrinsics.Vector256`1");
        core_v512_g_type = req_type(core_type_by_name, "System.Runtime.Intrinsics.Vector512`1");
        core_in_attr_type = req_type(core_type_by_name, "System.Runtime.InteropServices.InAttribute");
        core_rtth_type = req_type(core_type_by_name, "System.RuntimeTypeHandle");

        // Verify BigInteger struct flags & exact fields (_sign, _bits, 4 static constants)
        const uint32_t bi_flags = num.tables.get(2, prog.bigint_type & mask, 0);
        require((bi_flags & 0x11bfu) == 0x109u, "invalid System.Numerics.BigInteger type flags");
        const uint32_t f_sign = find_field(num, prog.bigint_type, "_sign", 0x23, {6, 8});
        const uint32_t f_bits = find_field(num, prog.bigint_type, "_bits", 0x23, {6, 0x1d, 9});
        require(f_sign + 1 == f_bits, "invalid BigInteger field order");
        field_map[{false, f_sign}] = {FieldKind::BigSign, 0, f_sign};
        field_map[{false, f_bits}] = {FieldKind::BigBits, 1, f_bits};

        prog.f_min_int = find_field(num, prog.bigint_type, "s_bnMinInt", 0x31, {6, 0x11, prog.bigint_type});
        prog.f_one_int = find_field(num, prog.bigint_type, "s_bnOneInt", 0x31, {6, 0x11, prog.bigint_type});
        prog.f_zero_int = find_field(num, prog.bigint_type, "s_bnZeroInt", 0x31, {6, 0x11, prog.bigint_type});
        prog.f_minus_one_int = find_field(num, prog.bigint_type, "s_bnMinusOneInt", 0x31, {6, 0x11, prog.bigint_type});
        field_map[{false, prog.f_min_int}] = {FieldKind::BigStatic, 0, prog.f_min_int};
        field_map[{false, prog.f_one_int}] = {FieldKind::BigStatic, 1, prog.f_one_int};
        field_map[{false, prog.f_zero_int}] = {FieldKind::BigStatic, 2, prog.f_zero_int};
        field_map[{false, prog.f_minus_one_int}] = {FieldKind::BigStatic, 3, prog.f_minus_one_int};

        // System.SR fields in Numerics
        const uint32_t sr_keys = find_field(num, num_sr_type, "s_usingResourceKeys", 0x31, {6, 2});
        const uint32_t sr_mgr = find_field(num, num_sr_type, "s_resourceManager", 0x11, {});
        field_map[{false, sr_keys}] = {FieldKind::SrUsingKeys, 0, sr_keys};
        field_map[{false, sr_mgr}] = {FieldKind::SrManager, 0, sr_mgr};

        // CoreLib HashCode, Index, Range, BitConverter fields
        const uint32_t core_bitconv_type = req_type(core_type_by_name, "System.BitConverter");
        const uint32_t bc_le = find_field(core, core_bitconv_type, "IsLittleEndian", 0x36, {6, 2});
        field_map[{true, bc_le}] = {FieldKind::BitConvLittleEndian, 0, bc_le};
        const uint32_t hc_seed = find_field(core, prog.hashcode_type, "s_seed", 0x31, {6, 9});
        prog.hashcode_seed_field = hc_seed;
        field_map[{true, hc_seed}] = {FieldKind::HashSeed, 0, hc_seed};
        const char* hc_names[8] = {"_v1", "_v2", "_v3", "_v4", "_queue1", "_queue2", "_queue3", "_length"};
        for (uint8_t idx = 0; idx < 8; ++idx) {
            const uint32_t f = find_field(core, prog.hashcode_type, hc_names[idx], 1, {6, 9});
            field_map[{true, f}] = {FieldKind::HashWord, idx, f};
        }
        const uint32_t idx_val = find_field(core, prog.index_type, "_value", 0x21, {6, 8});
        field_map[{true, idx_val}] = {FieldKind::IndexValue, 0, idx_val};
        const uint32_t rng_s = find_field(core, prog.range_type, "<Start>k__BackingField", 0x21, {6, 0x11, prog.index_type});
        const uint32_t rng_e = find_field(core, prog.range_type, "<End>k__BackingField", 0x21, {6, 0x11, prog.index_type});
        field_map[{true, rng_s}] = {FieldKind::RangeStart, 0, rng_s};
        field_map[{true, rng_e}] = {FieldKind::RangeEnd, 1, rng_e};

        // Resolve Range.GetOffsetAndLength & static initializers
        prog.range_get_offset_len = find_method(core, prog.range_type, "GetOffsetAndLength",
                                                {0x20, 1, 0x15, 0x11, prog.tuple2_type, 2, 8, 8, 8}).token;
        prog.bigint_cctor = find_method(num, prog.bigint_type, ".cctor", {0, 0, 1}, 0x1891).token;
        prog.hashcode_cctor = find_method(core, prog.hashcode_type, ".cctor", {0, 0, 1}, 0x1891).token;

        bind_body({false, prog.bigint_cctor}, 1);
        bind_body({true, prog.hashcode_cctor}, 1);

        // Resolve & bind all 107 supported public BigInteger declarations
        for (uint32_t id = 0; id < std::size(big_integer::members); ++id) {
            if (!supported_member_id(id)) continue;
            const auto& spec = big_integer::members[id];
            const auto pat = member_sig_pattern(spec);
            const auto& m = find_method(num, prog.bigint_type, spec.name, pat);
            bind_body({false, m.token}, 1);
            prog.member_roots[id] = m.token;
        }
        for (const auto& [id, tok] : prog.member_roots)
            prog.member_bytes[id] = reachable_bytes({false, tok});
    }
};

struct Slot {
    VKind kind = VKind::Void;
    uint64_t u64 = 0;
    LinkedBigInteger::BigVal big{};
    LinkedBigInteger::BigVal big2{};
    std::array<uint32_t, 8> words{};
    Space space = Space::None;
    bool ptr_local = false;
    uint32_t ptr_id = 0;
    uint32_t ptr_slot = 0;
    uint32_t ptr_off = 0;
    uint32_t ptr_limit = 0;
    uint32_t elem_count = 0;
    uint8_t stride = 0;

    static Slot make_i32(uint32_t v) noexcept {
        Slot s; s.kind = VKind::I32; s.u64 = v; return s;
    }
    static Slot make_i64(uint64_t v) noexcept {
        Slot s; s.kind = VKind::I64; s.u64 = v; return s;
    }
    static Slot make_native(uint64_t v) noexcept {
        Slot s; s.kind = VKind::NativeInt; s.u64 = v; return s;
    }
    static Slot make_big(LinkedBigInteger::BigVal v) noexcept {
        Slot s; s.kind = VKind::BigInt; s.big = v; return s;
    }
    static Slot make_uint_arr(uint32_t ref) noexcept {
        Slot s; s.kind = VKind::UIntArray; s.u64 = ref; return s;
    }
    static Slot make_byte_arr(uint32_t id) noexcept {
        Slot s; s.kind = VKind::ByteArray; s.u64 = id; return s;
    }
    static Slot make_span(Space sp, uint32_t id, uint32_t byte_off, uint32_t count, uint8_t st) noexcept {
        Slot s;
        s.kind = VKind::Span;
        s.space = sp;
        s.ptr_id = id;
        s.ptr_off = byte_off;
        s.ptr_limit = byte_off + count * st;
        s.elem_count = count;
        s.stride = st;
        return s;
    }
    static Slot make_ptr(Space sp, uint32_t id, bool local, uint32_t slot,
                         uint32_t off, uint32_t limit, uint8_t st = 1) noexcept {
        Slot s;
        s.kind = VKind::Ptr;
        s.space = sp;
        s.ptr_id = id;
        s.ptr_local = local;
        s.ptr_slot = slot;
        s.ptr_off = off;
        s.ptr_limit = limit;
        s.stride = st;
        return s;
    }
};

struct PendingEh {
    bool unwinding = false;
    uint32_t leave_target = 0;
    uint32_t handler_end = 0;
    ManagedThrow pending_throw{};
};

struct ExecFrame {
    const Body* body = nullptr;
    uint8_t stride = 0;
    std::vector<Slot> args;
    std::vector<Slot> locals;
    std::array<Slot, max_stack_depth> stack{};
    uint32_t sp = 0;
    std::vector<PendingEh> eh_stack;
};

struct ExcObject {
    const char* reason = nullptr;
    std::u16string message;
    std::u16string parameter;
    int32_t hresult = 0;
    bool has_actual_i32 = false;
    int32_t actual_i32 = 0;
};

struct Runner {
    const LinkedBigInteger::Program& prog;
    ArrayStatics& statics;
    Storage& storage;
    Bytes& bytes;
    FrameBlocks& blocks;
    uint32_t& min_int_bits_ref;
    const interp::Options& options;
    LinkedBigInteger::Trace* trace = nullptr;
    LinkedBigInteger::Result result{};

    std::deque<ExecFrame> frames;
    std::vector<std::u16string> strings;
    std::vector<ExcObject> exceptions;
    std::vector<std::vector<uint8_t>> localloc_bufs;
    uint32_t total_localloc = 0;
    uint32_t empty_byte_array_id = 0;
    bool res_manager_created = false;
    bool in_bigint_cctor = false;
    bool in_hashcode_cctor = false;
    std::map<uint32_t, LinkedBigInteger::BigVal> pending_bigint_statics;
    uint32_t pending_hash_seed = 0;
    bool has_pending_hash_seed = false;

    uint32_t intern_string(std::u16string text) {
        const uint32_t id = static_cast<uint32_t>(strings.size());
        strings.push_back(std::move(text));
        return id;
    }

    const std::u16string& get_string(const Slot& s) const {
        require(s.kind == VKind::String && s.u64 < strings.size(), "invalid string handle in BigInteger");
        return strings[static_cast<size_t>(s.u64)];
    }

    void emit(const Image* caller_img, const Method* caller, const Instruction* site,
              const Image* callee_img, const Method* callee, const char* kind) {
        if (!trace) return;
        if (trace->size() >= max_trace_events) throw metadata::ParseError{7, 0, "BigInteger audit trace limit"};
        trace->push_back({caller_img, caller, site, callee_img, callee, kind});
    }

    std::u16string core_resource(const std::u16string& key) const {
        try {
            return linked_resource(prog.core, key);
        } catch (const StorageError&) {
            return {};
        }
    }

    [[noreturn]] void throw_managed(const char* reason, std::u16string msg, std::u16string param,
                                    const Image* img, const Method* method, uint32_t il) {
        if (msg.empty()) {
            if (std::string_view(reason) == "System.DivideByZeroException")
                msg = core_resource(u"Arg_DivideByZero");
            else if (std::string_view(reason) == "System.OverflowException")
                msg = core_resource(u"Arg_OverflowException");
            else if (std::string_view(reason) == "System.ArgumentNullException")
                msg = core_resource(u"ArgumentNull_Generic");
            else if (std::string_view(reason) == "System.ArgumentOutOfRangeException")
                msg = core_resource(u"Arg_ArgumentOutOfRangeException");
        }
        throw ManagedThrow{reason, std::move(msg), std::move(param), default_hresult(reason), img, method, il};
    }

    Slot& deref_frame(const Slot& ptr) {
        require(ptr.kind == VKind::Ptr && ptr.space == Space::Frame && ptr.ptr_id < frames.size(),
                "invalid BigInteger frame pointer");
        auto& f = frames[ptr.ptr_id];
        auto& vec = ptr.ptr_local ? f.locals : f.args;
        require(ptr.ptr_slot < vec.size(), "frame pointer slot out of range");
        return vec[ptr.ptr_slot];
    }

    uint32_t alloc_uint_array(int32_t len) {
        if (len < 0) throw_managed("System.OverflowException", {}, {}, nullptr, nullptr, 0);
        if (static_cast<uint32_t>(len) > max_uint_array_len)
            throw metadata::ParseError{7, 0, "BigInteger array allocation limit"};
        try {
            return storage.array(len);
        } catch (const StorageError& err) {
            throw metadata::ParseError{err.status, 0, err.reason};
        }
    }

    uint32_t uint_array_len(uint32_t ref) const {
        require(ref != 0, "null uint[] dereference in BigInteger");
        try {
            return static_cast<uint32_t>(storage.length(ref));
        } catch (const StorageError& err) {
            throw metadata::ParseError{err.status, 0, err.reason};
        }
    }

    uint32_t read_uint_elem(uint32_t ref, uint32_t idx) const {
        require(ref != 0, "null uint[] read in BigInteger");
        try {
            return static_cast<uint32_t>(storage.element(ref, static_cast<int32_t>(idx)));
        } catch (const StorageError& err) {
            throw metadata::ParseError{err.status, 0, err.reason};
        }
    }

    void write_uint_elem(uint32_t ref, uint32_t idx, uint32_t val) {
        require(ref != 0, "null uint[] write in BigInteger");
        try {
            storage.set_element(ref, static_cast<int32_t>(idx), static_cast<int32_t>(val));
        } catch (const StorageError& err) {
            throw metadata::ParseError{err.status, 0, err.reason};
        }
    }

    uint32_t alloc_byte_array(int32_t len) {
        if (len < 0) throw_managed("System.OverflowException", {}, {}, nullptr, nullptr, 0);
        try {
            return bytes.create(len);
        } catch (const StorageError& err) {
            throw metadata::ParseError{err.status, 0, err.reason};
        }
    }

    uint32_t get_empty_byte_array() {
        if (!empty_byte_array_id) empty_byte_array_id = alloc_byte_array(0);
        return empty_byte_array_id;
    }

    uint8_t read_space_byte(Space sp, uint32_t id, uint32_t off, uint32_t limit) const {
        require(off < limit, "checked byte read out of range in BigInteger");
        switch (sp) {
        case Space::UIntArray: {
            const uint32_t word = read_uint_elem(id, off >> 2);
            return static_cast<uint8_t>((word >> ((off & 3u) * 8u)) & 0xffu);
        }
        case Space::ByteArray:
            try { return bytes.read(id, off); }
            catch (const StorageError& err) { throw metadata::ParseError{err.status, 0, err.reason}; }
        case Space::StackBytes:
            try { return static_cast<uint8_t>(blocks.read(id, off, 1)); }
            catch (const StorageError& err) { throw metadata::ParseError{err.status, 0, err.reason}; }
        case Space::Localloc:
            require(id < localloc_bufs.size() && off < localloc_bufs[id].size(), "localloc read out of range");
            return localloc_bufs[id][off];
        case Space::RvaTable:
            require(off < prog.log2_debruijn.size(), "FieldRVA read out of range");
            return prog.log2_debruijn[off];
        default:
            throw metadata::ParseError{3, 0, "invalid byte read space in BigInteger"};
        }
    }

    void write_space_byte(Space sp, uint32_t id, uint32_t off, uint32_t limit, uint8_t val) {
        require(off < limit, "checked byte write out of range in BigInteger");
        switch (sp) {
        case Space::UIntArray: {
            const uint32_t wi = off >> 2;
            const uint32_t sh = (off & 3u) * 8u;
            const uint32_t cur = read_uint_elem(id, wi);
            write_uint_elem(id, wi, (cur & ~(0xffu << sh)) | (uint32_t{val} << sh));
            return;
        }
        case Space::ByteArray:
            try { bytes.write(id, off, val); return; }
            catch (const StorageError& err) { throw metadata::ParseError{err.status, 0, err.reason}; }
        case Space::StackBytes:
            try { blocks.write(id, off, 1, val); return; }
            catch (const StorageError& err) { throw metadata::ParseError{err.status, 0, err.reason}; }
        case Space::Localloc:
            require(id < localloc_bufs.size() && off < localloc_bufs[id].size(), "localloc write out of range");
            localloc_bufs[id][off] = val;
            return;
        default:
            throw metadata::ParseError{3, 0, "invalid byte write space in BigInteger"};
        }
    }

    uint32_t read_space_u32(Space sp, uint32_t id, uint32_t off, uint32_t limit) const {
        require(off <= limit && 4u <= limit - off, "checked u32 read out of range in BigInteger");
        if (sp == Space::UIntArray && (off & 3u) == 0) return read_uint_elem(id, off >> 2);
        if (sp == Space::Localloc) {
            require(id < localloc_bufs.size() && off + 4u <= localloc_bufs[id].size(), "localloc u32 out of range");
            const auto& v = localloc_bufs[id];
            return uint32_t{v[off]} | (uint32_t{v[off + 1]} << 8) |
                   (uint32_t{v[off + 2]} << 16) | (uint32_t{v[off + 3]} << 24);
        }
        return uint32_t{read_space_byte(sp, id, off, limit)} |
               (uint32_t{read_space_byte(sp, id, off + 1, limit)} << 8) |
               (uint32_t{read_space_byte(sp, id, off + 2, limit)} << 16) |
               (uint32_t{read_space_byte(sp, id, off + 3, limit)} << 24);
    }

    void write_space_u32(Space sp, uint32_t id, uint32_t off, uint32_t limit, uint32_t val) {
        require(off <= limit && 4u <= limit - off, "checked u32 write out of range in BigInteger");
        if (sp == Space::UIntArray && (off & 3u) == 0) { write_uint_elem(id, off >> 2, val); return; }
        if (sp == Space::Localloc) {
            require(id < localloc_bufs.size() && off + 4u <= localloc_bufs[id].size(), "localloc u32 out of range");
            auto& v = localloc_bufs[id];
            v[off] = static_cast<uint8_t>(val & 0xffu);
            v[off + 1] = static_cast<uint8_t>((val >> 8) & 0xffu);
            v[off + 2] = static_cast<uint8_t>((val >> 16) & 0xffu);
            v[off + 3] = static_cast<uint8_t>((val >> 24) & 0xffu);
            return;
        }
        write_space_byte(sp, id, off, limit, static_cast<uint8_t>(val & 0xffu));
        write_space_byte(sp, id, off + 1, limit, static_cast<uint8_t>((val >> 8) & 0xffu));
        write_space_byte(sp, id, off + 2, limit, static_cast<uint8_t>((val >> 16) & 0xffu));
        write_space_byte(sp, id, off + 3, limit, static_cast<uint8_t>((val >> 24) & 0xffu));
    }

    uint64_t read_ptr_scalar(const Slot& ptr, uint32_t width) {
        require(ptr.kind == VKind::Ptr, "expected pointer for indirect read");
        if (ptr.space == Space::Frame) {
            const Slot& target = deref_frame(ptr);
            if (target.kind == VKind::I32) { require(width == 4 && ptr.ptr_off == 0, "invalid I32 read"); return static_cast<uint32_t>(target.u64); }
            if (target.kind == VKind::I64 || target.kind == VKind::NativeInt) {
                require(width == 8 && ptr.ptr_off == 0, "invalid I64 read"); return target.u64;
            }
            if (target.kind == VKind::HashState) {
                require(width == 4 && (ptr.ptr_off & 3u) == 0 && ptr.ptr_off < 32u, "invalid HashState read");
                return target.words[ptr.ptr_off >> 2];
            }
            if (target.kind == VKind::IndexVal) {
                require(width == 4 && ptr.ptr_off == 0, "invalid Index read");
                return static_cast<uint32_t>(target.u64);
            }
            throw metadata::ParseError{3, 0, "unsupported frame indirect read"};
        }
        if (width == 1) return read_space_byte(ptr.space, ptr.ptr_id, ptr.ptr_off, ptr.ptr_limit);
        if (width == 4) return read_space_u32(ptr.space, ptr.ptr_id, ptr.ptr_off, ptr.ptr_limit);
        if (width == 8) {
            const uint32_t lo = read_space_u32(ptr.space, ptr.ptr_id, ptr.ptr_off, ptr.ptr_limit);
            const uint32_t hi = read_space_u32(ptr.space, ptr.ptr_id, ptr.ptr_off + 4u, ptr.ptr_limit);
            return uint64_t{lo} | (uint64_t{hi} << 32);
        }
        throw metadata::ParseError{3, 0, "unsupported indirect read width"};
    }

    void write_ptr_scalar(const Slot& ptr, uint32_t width, uint64_t val) {
        require(ptr.kind == VKind::Ptr, "expected pointer for indirect write");
        if (ptr.space == Space::OutI32) {
            require(width == 4 && ptr.ptr_off == 0, "invalid out int write");
            result.out_i32 = to_i32(val);
            result.has_out_i32 = true;
            return;
        }
        if (ptr.space == Space::Frame) {
            Slot& target = deref_frame(ptr);
            if (target.kind == VKind::I32) {
                require(width == 4 && ptr.ptr_off == 0, "invalid I32 write");
                target.u64 = static_cast<uint32_t>(val);
                return;
            }
            if (target.kind == VKind::I64 || target.kind == VKind::NativeInt) {
                require(width == 8 && ptr.ptr_off == 0, "invalid I64 write");
                target.u64 = val;
                return;
            }
            if (target.kind == VKind::HashState) {
                require(width == 4 && (ptr.ptr_off & 3u) == 0 && ptr.ptr_off < 32u, "invalid HashState write");
                target.words[ptr.ptr_off >> 2] = static_cast<uint32_t>(val);
                return;
            }
            throw metadata::ParseError{3, 0, "unsupported frame indirect write"};
        }
        if (width == 1) { write_space_byte(ptr.space, ptr.ptr_id, ptr.ptr_off, ptr.ptr_limit, static_cast<uint8_t>(val)); return; }
        if (width == 4) { write_space_u32(ptr.space, ptr.ptr_id, ptr.ptr_off, ptr.ptr_limit, static_cast<uint32_t>(val)); return; }
        if (width == 8) {
            write_space_u32(ptr.space, ptr.ptr_id, ptr.ptr_off, ptr.ptr_limit, static_cast<uint32_t>(val));
            write_space_u32(ptr.space, ptr.ptr_id, ptr.ptr_off + 4u, ptr.ptr_limit, static_cast<uint32_t>(val >> 32));
            return;
        }
        throw metadata::ParseError{3, 0, "unsupported indirect write width"};
    }

    Slot& resolve_span_slot(const Slot& recv) {
        if (recv.kind == VKind::Ptr) return deref_frame(recv);
        throw metadata::ParseError{3, 0, "expected span receiver pointer"};
    }

    std::u16string format_arg(const Slot& s) const {
        if (s.kind == VKind::String) return s.u64 == UINT32_MAX ? std::u16string{} : get_string(s);
        if (s.kind == VKind::BoxedI32 || s.kind == VKind::I32) {
            const auto t = std::to_string(to_i32(s.u64));
            return {t.begin(), t.end()};
        }
        throw metadata::ParseError{5, 0, "unsupported SR.Format argument in BigInteger"};
    }

    void ensure_bigint_cctor(const Image* caller_img, const Method* caller, const Instruction* site) {
        auto& wf = statics.wide_fields(prog.numerics.image, prog.bigint_type);
        if (!wf.values.empty()) return;
        require(!in_bigint_cctor, "re-entrant BigInteger..cctor");
        in_bigint_cctor = true;
        pending_bigint_statics.clear();
        const auto& body = prog.bodies.at({false, prog.bigint_cctor});
        emit(caller_img, caller, site, &prog.numerics.image, body.fn.method, "enter");
        try {
            (void)exec_frame(body, {}, 0);
        } catch (...) {
            in_bigint_cctor = false;
            pending_bigint_statics.clear();
            emit(caller_img, caller, site, &prog.numerics.image, body.fn.method, "unwind");
            throw;
        }
        in_bigint_cctor = false;
        emit(caller_img, caller, site, &prog.numerics.image, body.fn.method, "return");
        require(pending_bigint_statics.size() == 4, "incomplete BigInteger..cctor initialization");
        for (const auto& [ftok, bv] : pending_bigint_statics) {
            const uint32_t len = bv.bits_ref ? uint_array_len(bv.bits_ref) : 0u;
            const uint32_t w0 = len ? read_uint_elem(bv.bits_ref, 0) : 0u;
            wf.values[ftok] = {static_cast<uint32_t>(bv.sign), len, w0, 1u};
            if (ftok == prog.f_min_int && bv.bits_ref) min_int_bits_ref = bv.bits_ref;
        }
    }

    LinkedBigInteger::BigVal read_bigint_static(uint32_t field_tok, const Image* caller_img,
                                                const Method* caller, const Instruction* site) {
        ensure_bigint_cctor(caller_img, caller, site);
        const auto& wf = statics.wide_fields(prog.numerics.image, prog.bigint_type);
        const auto& rec = wf.values.at(field_tok);
        const int32_t sign = to_i32(rec[0]);
        if (rec[1] == 0) return {sign, 0u};
        // s_bnMinInt has a 1-word uint[]{0x80000000}. Reuse/restore GC-rooted array.
        if (!min_int_bits_ref || !storage.alive(min_int_bits_ref)) {
            min_int_bits_ref = alloc_uint_array(static_cast<int32_t>(rec[1]));
            write_uint_elem(min_int_bits_ref, 0, rec[2]);
        }
        return {sign, min_int_bits_ref};
    }

    uint32_t ensure_hash_seed(const Image* caller_img, const Method* caller, const Instruction* site) {
        auto& wf = statics.wide_fields(prog.core.image, prog.hashcode_type);
        // Share the actual CoreLib FieldDef with direct System.HashCode calls.
        const auto seed = wf.values.find(prog.hashcode_seed_field);
        if (seed != wf.values.end()) return seed->second[0];
        require(!in_hashcode_cctor, "re-entrant HashCode..cctor");
        in_hashcode_cctor = true;
        has_pending_hash_seed = false;
        const auto& body = prog.bodies.at({true, prog.hashcode_cctor});
        emit(caller_img, caller, site, &prog.core.image, body.fn.method, "enter");
        try {
            (void)exec_frame(body, {}, 0);
        } catch (...) {
            in_hashcode_cctor = false;
            emit(caller_img, caller, site, &prog.core.image, body.fn.method, "unwind");
            throw;
        }
        in_hashcode_cctor = false;
        emit(caller_img, caller, site, &prog.core.image, body.fn.method, "return");
        require(has_pending_hash_seed, "incomplete HashCode..cctor initialization");
        wf.values[prog.hashcode_seed_field] = {pending_hash_seed, 0, 0, 0};
        return pending_hash_seed;
    }

    Slot run_service(const CallOp& c, const std::vector<Slot>& args, uint8_t frame_stride,
                     const Image* caller_img, const Method* caller, const Instruction* site) {
        const uint8_t st = c.stride ? c.stride : frame_stride;
        switch (c.service) {
        case ServiceKind::HardwareFalse:
        case ServiceKind::IsRefOrContainsRefs:
            return Slot::make_i32(0);
        case ServiceKind::Is64BitProcess:
            return Slot::make_i32(sizeof(void*) == 8 ? 1u : 0u);
        case ServiceKind::InteropGetRandomBytes: {
            require(args.size() == 2 && args[0].kind == VKind::Ptr && args[1].kind == VKind::I32,
                    "invalid GetRandomBytes args");
            const uint32_t len = static_cast<uint32_t>(args[1].u64);
            require(len == 4u, "unexpected HashCode seed size");
            std::random_device rd;
            uint32_t seed = rd();
            if (!seed) seed = 0x9e3779b9u;
            write_ptr_scalar(args[0], 4, seed);
            return {};
        }
        case ServiceKind::Int32IsNegative:
            require(args.size() == 1 && args[0].kind == VKind::I32, "invalid Int32.IsNegative");
            return Slot::make_i32(to_i32(args[0].u64) < 0 ? 1u : 0u);
        case ServiceKind::Int32GetHashCode:
            require(args.size() == 1 && args[0].kind == VKind::Ptr, "invalid Int32.GetHashCode");
            return Slot::make_i32(static_cast<uint32_t>(read_ptr_scalar(args[0], 4)));
        case ServiceKind::RuntimeHelpersHashCode:
            return Slot::make_i32(0);
        case ServiceKind::TypeGetFromHandle:
            require(args.size() == 1 && args[0].kind == VKind::TypeHandle, "invalid Type.GetTypeFromHandle");
            return args[0];
        case ServiceKind::ResManagerCtor: {
            require(args.size() == 1 && args[0].kind == VKind::TypeHandle, "invalid ResourceManager..ctor");
            Slot rm;
            rm.kind = VKind::ResManager;
            rm.u64 = args[0].u64;
            return rm;
        }
        case ServiceKind::ResManagerGetString: {
            require(args.size() == 2 && args[0].kind == VKind::ResManager && args[1].kind == VKind::String,
                    "invalid ResourceManager.GetString");
            try {
                auto text = linked_resource(prog.numerics, prog.sr_resource_type, get_string(args[1]));
                Slot s;
                s.kind = VKind::String;
                s.u64 = intern_string(std::move(text));
                return s;
            } catch (const StorageError& err) {
                throw metadata::ParseError{err.status, 0, err.reason};
            }
        }
        case ServiceKind::SrGetResourceString: {
            require(args.size() == 1 && args[0].kind == VKind::String, "invalid CoreLib SR.GetResourceString");
            try {
                auto text = linked_resource(prog.core, get_string(args[0]));
                Slot s;
                s.kind = VKind::String;
                s.u64 = intern_string(std::move(text));
                return s;
            } catch (const StorageError& err) {
                throw metadata::ParseError{err.status, 0, err.reason};
            }
        }
        case ServiceKind::SrFormat2: {
            require(args.size() == 3 && args[0].kind == VKind::String, "invalid CoreLib SR.Format");
            try {
                auto text = linked_format(get_string(args[0]), format_arg(args[1]), format_arg(args[2]));
                Slot s;
                s.kind = VKind::String;
                s.u64 = intern_string(std::move(text));
                return s;
            } catch (const StorageError& err) {
                throw metadata::ParseError{err.status, 0, err.reason};
            }
        }
        case ServiceKind::ArrayPoolShared: {
            Slot p; p.kind = VKind::ArrayPool; p.u64 = 1; return p;
        }
        case ServiceKind::ArrayPoolRent: {
            require(args.size() == 2 && args[0].kind == VKind::ArrayPool && args[1].kind == VKind::I32,
                    "invalid ArrayPool.Rent");
            const int32_t min_len = to_i32(args[1].u64);
            if (min_len < 0)
                throw_managed("System.ArgumentOutOfRangeException", {}, u"minimumLength",
                              caller_img, caller, site ? site->il : 0);
            uint32_t cap = 16;
            while (cap < static_cast<uint32_t>(min_len) && cap < max_uint_array_len) cap <<= 1;
            if (cap < static_cast<uint32_t>(min_len)) cap = static_cast<uint32_t>(min_len);
            return Slot::make_uint_arr(alloc_uint_array(static_cast<int32_t>(cap)));
        }
        case ServiceKind::ArrayPoolReturn: {
            require(args.size() == 3 && args[0].kind == VKind::ArrayPool && args[1].kind == VKind::UIntArray,
                    "invalid ArrayPool.Return");
            const uint32_t ref = static_cast<uint32_t>(args[1].u64);
            if (ref && args[2].u64 != 0) {
                const uint32_t len = uint_array_len(ref);
                for (uint32_t i = 0; i < len; ++i) write_uint_elem(ref, i, 0);
            }
            return {};
        }
        case ServiceKind::ArrayEmptyByte:
            return Slot::make_byte_arr(get_empty_byte_array());
        case ServiceKind::ArrayCopy: {
            require(args.size() == 3 && args[2].kind == VKind::I32, "invalid Array.Copy");
            const int32_t len = to_i32(args[2].u64);
            require(len >= 0, "negative Array.Copy length");
            if (args[0].kind == VKind::UIntArray && args[1].kind == VKind::UIntArray) {
                const uint32_t src = static_cast<uint32_t>(args[0].u64);
                const uint32_t dst = static_cast<uint32_t>(args[1].u64);
                require(static_cast<uint32_t>(len) <= uint_array_len(src) &&
                        static_cast<uint32_t>(len) <= uint_array_len(dst), "Array.Copy bounds");
                std::vector<uint32_t> tmp(static_cast<size_t>(len));
                for (uint32_t i = 0; i < static_cast<uint32_t>(len); ++i) tmp[i] = read_uint_elem(src, i);
                for (uint32_t i = 0; i < static_cast<uint32_t>(len); ++i) write_uint_elem(dst, i, tmp[i]);
                return {};
            }
            if (args[0].kind == VKind::ByteArray && args[1].kind == VKind::ByteArray) {
                const uint32_t src = static_cast<uint32_t>(args[0].u64);
                const uint32_t dst = static_cast<uint32_t>(args[1].u64);
                std::vector<uint8_t> tmp(static_cast<size_t>(len));
                for (uint32_t i = 0; i < static_cast<uint32_t>(len); ++i) tmp[i] = bytes.read(src, i);
                for (uint32_t i = 0; i < static_cast<uint32_t>(len); ++i) bytes.write(dst, i, tmp[i]);
                return {};
            }
            throw metadata::ParseError{3, 0, "unsupported Array.Copy element types"};
        }
        case ServiceKind::SpanCtorPtr: {
            require(args.size() == 2 && args[0].kind == VKind::Ptr && args[1].kind == VKind::I32,
                    "invalid Span(void*, int)");
            const int32_t count = to_i32(args[1].u64);
            if (count < 0)
                throw_managed("System.ArgumentOutOfRangeException", {}, u"length",
                              caller_img, caller, site ? site->il : 0);
            const uint32_t byte_len = static_cast<uint32_t>(count) * st;
            require(args[0].ptr_off <= args[0].ptr_limit && byte_len <= args[0].ptr_limit - args[0].ptr_off,
                    "Span(void*, int) exceeds buffer");
            return Slot::make_span(args[0].space, args[0].ptr_id, args[0].ptr_off, static_cast<uint32_t>(count), st);
        }
        case ServiceKind::SpanCtorArray:
        case ServiceKind::MemExtAsSpan1: {
            require(args.size() == 1, "invalid Span(T[])");
            if (args[0].kind == VKind::UIntArray) {
                const uint32_t ref = static_cast<uint32_t>(args[0].u64);
                if (!ref) return Slot::make_span(Space::None, 0, 0, 0, 4);
                return Slot::make_span(Space::UIntArray, ref, 0, uint_array_len(ref), 4);
            }
            if (args[0].kind == VKind::ByteArray) {
                const uint32_t id = static_cast<uint32_t>(args[0].u64);
                if (!id) return Slot::make_span(Space::None, 0, 0, 0, 1);
                return Slot::make_span(Space::ByteArray, id, 0, bytes.size(id), 1);
            }
            if (args[0].kind == VKind::ObjectRef && args[0].u64 == 0)
                return Slot::make_span(Space::None, 0, 0, 0, st ? st : 4);
            throw metadata::ParseError{3, 0, "invalid array for Span conversion"};
        }
        case ServiceKind::SpanCtorRef: {
            require(args.size() == 1 && args[0].kind == VKind::Ptr, "invalid ReadOnlySpan(in T)");
            // For stack/frame `in uint`, create a 1-element checked span over a 4-byte localloc snapshot or frame ptr!
            // Note: in BigInteger, ReadOnlySpan<uint>(in uint) is always over a local uint variable passed down.
            // Snapshot/alias into Frame pointer directly via a Frame-backed Span!
            Slot sp;
            sp.kind = VKind::Span;
            sp.space = args[0].space;
            sp.ptr_id = args[0].ptr_id;
            sp.ptr_local = args[0].ptr_local;
            sp.ptr_slot = args[0].ptr_slot;
            sp.ptr_off = args[0].ptr_off;
            sp.ptr_limit = args[0].ptr_off + st;
            sp.elem_count = 1;
            sp.stride = st;
            return sp;
        }
        case ServiceKind::SpanFromSpan:
            require(args.size() == 1 && args[0].kind == VKind::Span, "invalid Span->ReadOnlySpan");
            return args[0];
        case ServiceKind::SpanGetLength: {
            const Slot& sp = resolve_span_slot(args.at(0));
            return Slot::make_i32(sp.elem_count);
        }
        case ServiceKind::SpanGetIsEmpty: {
            const Slot& sp = resolve_span_slot(args.at(0));
            return Slot::make_i32(sp.elem_count == 0 ? 1u : 0u);
        }
        case ServiceKind::SpanGetItem: {
            const Slot& sp = resolve_span_slot(args.at(0));
            const uint32_t idx = static_cast<uint32_t>(args.at(1).u64);
            if (idx >= sp.elem_count)
                throw_managed("System.IndexOutOfRangeException", {}, {}, caller_img, caller, site ? site->il : 0);
            const uint8_t s = sp.stride ? sp.stride : st;
            return Slot::make_ptr(sp.space, sp.ptr_id, sp.ptr_local, sp.ptr_slot,
                                  sp.ptr_off + idx * s, sp.ptr_limit, s);
        }
        case ServiceKind::SpanSlice1: {
            const Slot& sp = resolve_span_slot(args.at(0));
            const uint32_t start = static_cast<uint32_t>(args.at(1).u64);
            if (start > sp.elem_count)
                throw_managed("System.ArgumentOutOfRangeException", {}, u"start", caller_img, caller, site ? site->il : 0);
            const uint8_t s = sp.stride ? sp.stride : st;
            return Slot::make_span(sp.space, sp.ptr_id, sp.ptr_off + start * s, sp.elem_count - start, s);
        }
        case ServiceKind::SpanSlice2: {
            const Slot& sp = resolve_span_slot(args.at(0));
            const uint32_t start = static_cast<uint32_t>(args.at(1).u64);
            const uint32_t len = static_cast<uint32_t>(args.at(2).u64);
            if (start > sp.elem_count || len > sp.elem_count - start)
                throw_managed("System.ArgumentOutOfRangeException", {}, {}, caller_img, caller, site ? site->il : 0);
            const uint8_t s = sp.stride ? sp.stride : st;
            return Slot::make_span(sp.space, sp.ptr_id, sp.ptr_off + start * s, len, s);
        }
        case ServiceKind::SpanClear: {
            const Slot& sp = resolve_span_slot(args.at(0));
            const uint8_t s = sp.stride ? sp.stride : 4;
            for (uint32_t i = 0; i < sp.elem_count; ++i) {
                if (s == 4) write_space_u32(sp.space, sp.ptr_id, sp.ptr_off + i * 4u, sp.ptr_limit, 0);
                else write_space_byte(sp.space, sp.ptr_id, sp.ptr_off + i, sp.ptr_limit, 0);
            }
            return {};
        }
        case ServiceKind::SpanFill: {
            const Slot& sp = resolve_span_slot(args.at(0));
            const uint32_t val = static_cast<uint32_t>(args.at(1).u64);
            const uint8_t s = sp.stride ? sp.stride : 4;
            for (uint32_t i = 0; i < sp.elem_count; ++i) {
                if (s == 4) write_space_u32(sp.space, sp.ptr_id, sp.ptr_off + i * 4u, sp.ptr_limit, val);
                else write_space_byte(sp.space, sp.ptr_id, sp.ptr_off + i, sp.ptr_limit, static_cast<uint8_t>(val));
            }
            return {};
        }
        case ServiceKind::SpanCopyTo: {
            const Slot& src = resolve_span_slot(args.at(0));
            const Slot& dst = args.at(1);
            require(dst.kind == VKind::Span, "invalid Span.CopyTo destination");
            if (src.elem_count > dst.elem_count)
                throw_managed("System.ArgumentException", {}, u"destination", caller_img, caller, site ? site->il : 0);
            const uint8_t s = src.stride ? src.stride : (dst.stride ? dst.stride : st);
            const uint32_t nbytes = src.elem_count * s;
            // Copy via temporary buffer for overlap safety (Memmove semantics!)
            std::vector<uint8_t> tmp(nbytes);
            if (src.space == Space::Frame) {
                const uint32_t v = static_cast<uint32_t>(read_ptr_scalar(
                    Slot::make_ptr(src.space, src.ptr_id, src.ptr_local, src.ptr_slot, src.ptr_off, src.ptr_limit, s), s));
                for (uint32_t k = 0; k < s; ++k) tmp[k] = static_cast<uint8_t>((v >> (k * 8u)) & 0xffu);
            } else {
                for (uint32_t i = 0; i < nbytes; ++i)
                    tmp[i] = read_space_byte(src.space, src.ptr_id, src.ptr_off + i, src.ptr_limit);
            }
            for (uint32_t i = 0; i < nbytes; ++i)
                write_space_byte(dst.space, dst.ptr_id, dst.ptr_off + i, dst.ptr_limit, tmp[i]);
            return {};
        }
        case ServiceKind::SpanToArray: {
            const Slot& sp = resolve_span_slot(args.at(0));
            const uint8_t s = sp.stride ? sp.stride : 4;
            if (s == 4) {
                const uint32_t ref = alloc_uint_array(static_cast<int32_t>(sp.elem_count));
                for (uint32_t i = 0; i < sp.elem_count; ++i) {
                    uint32_t v = 0;
                    if (sp.space == Space::Frame)
                        v = static_cast<uint32_t>(read_ptr_scalar(
                            Slot::make_ptr(sp.space, sp.ptr_id, sp.ptr_local, sp.ptr_slot, sp.ptr_off, sp.ptr_limit, 4), 4));
                    else
                        v = read_space_u32(sp.space, sp.ptr_id, sp.ptr_off + i * 4u, sp.ptr_limit);
                    write_uint_elem(ref, i, v);
                }
                return Slot::make_uint_arr(ref);
            }
            const uint32_t id = alloc_byte_array(static_cast<int32_t>(sp.elem_count));
            for (uint32_t i = 0; i < sp.elem_count; ++i)
                bytes.write(id, i, read_space_byte(sp.space, sp.ptr_id, sp.ptr_off + i, sp.ptr_limit));
            return Slot::make_byte_arr(id);
        }
        case ServiceKind::SpanOpEquality: {
            const Slot& a = args.at(0);
            const Slot& b = args.at(1);
            require(a.kind == VKind::Span && b.kind == VKind::Span, "invalid Span.op_Equality");
            const bool eq = a.elem_count == b.elem_count && a.space == b.space &&
                            a.ptr_id == b.ptr_id && a.ptr_off == b.ptr_off &&
                            a.ptr_local == b.ptr_local && a.ptr_slot == b.ptr_slot;
            return Slot::make_i32(eq ? 1u : 0u);
        }
        case ServiceKind::MemExtAsSpan3: {
            const uint32_t ref = static_cast<uint32_t>(args.at(0).u64);
            const uint32_t start = static_cast<uint32_t>(args.at(1).u64);
            const uint32_t len = static_cast<uint32_t>(args.at(2).u64);
            if (!ref) {
                if (start != 0 || len != 0)
                    throw_managed("System.ArgumentOutOfRangeException", {}, {}, caller_img, caller, site ? site->il : 0);
                return Slot::make_span(Space::None, 0, 0, 0, 4);
            }
            const uint32_t total = uint_array_len(ref);
            if (start > total || len > total - start)
                throw_managed("System.ArgumentOutOfRangeException", {}, {}, caller_img, caller, site ? site->il : 0);
            return Slot::make_span(Space::UIntArray, ref, start * 4u, len, 4);
        }
        case ServiceKind::MemExtAsSpanRange: {
            const uint32_t ref = static_cast<uint32_t>(args.at(0).u64);
            const uint32_t total = ref ? uint_array_len(ref) : 0u;
            // Execute real CoreLib System.Range::GetOffsetAndLength(int)!
            const auto& rbody = prog.bodies.at({true, prog.range_get_offset_len});
            auto& cur = frames.back();
            const uint32_t fidx = static_cast<uint32_t>(frames.size() - 1);
            const uint32_t scratch_pos = static_cast<uint32_t>(cur.locals.size());
            cur.locals.push_back(args.at(1));
            struct Trim { std::vector<Slot>& v; uint32_t n; ~Trim() { v.resize(n); } } trim{cur.locals, scratch_pos};
            Slot rptr = Slot::make_ptr(Space::Frame, fidx, true, scratch_pos, 0, 8, 4);
            emit(caller_img, caller, site, &prog.core.image, rbody.fn.method, "enter");
            Slot pair;
            try {
                pair = exec_frame(rbody, {rptr, Slot::make_i32(total)}, 4);
            } catch (...) {
                emit(caller_img, caller, site, &prog.core.image, rbody.fn.method, "unwind");
                throw;
            }
            emit(caller_img, caller, site, &prog.core.image, rbody.fn.method, "return");
            const uint32_t start = pair.words[0];
            const uint32_t len = pair.words[1];
            if (!ref) return Slot::make_span(Space::None, 0, 0, 0, 4);
            return Slot::make_span(Space::UIntArray, ref, start * 4u, len, 4);
        }
        case ServiceKind::MemExtCopyTo: {
            const uint32_t ref = static_cast<uint32_t>(args.at(0).u64);
            const Slot& dst = args.at(1);
            require(dst.kind == VKind::Span, "invalid MemoryExtensions.CopyTo dst");
            const uint32_t len = ref ? uint_array_len(ref) : 0u;
            if (len > dst.elem_count)
                throw_managed("System.ArgumentException", {}, u"destination", caller_img, caller, site ? site->il : 0);
            std::vector<uint32_t> tmp(len);
            for (uint32_t i = 0; i < len; ++i) tmp[i] = read_uint_elem(ref, i);
            for (uint32_t i = 0; i < len; ++i)
                write_space_u32(dst.space, dst.ptr_id, dst.ptr_off + i * 4u, dst.ptr_limit, tmp[i]);
            return {};
        }
        case ServiceKind::MemExtReverseByte: {
            const Slot& sp = args.at(0);
            require(sp.kind == VKind::Span, "invalid Reverse<byte>");
            for (uint32_t i = 0, j = sp.elem_count; i + 1 < j; ++i, --j) {
                const uint8_t a = read_space_byte(sp.space, sp.ptr_id, sp.ptr_off + i, sp.ptr_limit);
                const uint8_t b = read_space_byte(sp.space, sp.ptr_id, sp.ptr_off + (j - 1), sp.ptr_limit);
                write_space_byte(sp.space, sp.ptr_id, sp.ptr_off + i, sp.ptr_limit, b);
                write_space_byte(sp.space, sp.ptr_id, sp.ptr_off + (j - 1), sp.ptr_limit, a);
            }
            return {};
        }
        case ServiceKind::MemExtSeqEqualU32: {
            const Slot& a = args.at(0);
            const Slot& b = args.at(1);
            if (a.elem_count != b.elem_count) return Slot::make_i32(0);
            for (uint32_t i = 0; i < a.elem_count; ++i) {
                if (read_space_u32(a.space, a.ptr_id, a.ptr_off + i * 4u, a.ptr_limit) !=
                    read_space_u32(b.space, b.ptr_id, b.ptr_off + i * 4u, b.ptr_limit))
                    return Slot::make_i32(0);
            }
            return Slot::make_i32(1);
        }
        case ServiceKind::MemExtContainsExceptU32: {
            const Slot& sp = args.at(0);
            const uint32_t val = static_cast<uint32_t>(args.at(1).u64);
            for (uint32_t i = 0; i < sp.elem_count; ++i) {
                if (read_space_u32(sp.space, sp.ptr_id, sp.ptr_off + i * 4u, sp.ptr_limit) != val)
                    return Slot::make_i32(1);
            }
            return Slot::make_i32(0);
        }
        case ServiceKind::MemExtIndexExceptU32: {
            const Slot& sp = args.at(0);
            const uint32_t val = static_cast<uint32_t>(args.at(1).u64);
            for (uint32_t i = 0; i < sp.elem_count; ++i) {
                if (read_space_u32(sp.space, sp.ptr_id, sp.ptr_off + i * 4u, sp.ptr_limit) != val)
                    return Slot::make_i32(i);
            }
            return Slot::make_i32(UINT32_MAX);
        }
        case ServiceKind::MemExtLastExceptU32: {
            const Slot& sp = args.at(0);
            const uint32_t val = static_cast<uint32_t>(args.at(1).u64);
            for (uint32_t i = sp.elem_count; i > 0; --i) {
                if (read_space_u32(sp.space, sp.ptr_id, sp.ptr_off + (i - 1) * 4u, sp.ptr_limit) != val)
                    return Slot::make_i32(i - 1);
            }
            return Slot::make_i32(UINT32_MAX);
        }
        case ServiceKind::MemExtTrimStartU32: {
            const Slot& sp = args.at(0);
            const uint32_t val = static_cast<uint32_t>(args.at(1).u64);
            uint32_t start = 0;
            while (start < sp.elem_count &&
                   read_space_u32(sp.space, sp.ptr_id, sp.ptr_off + start * 4u, sp.ptr_limit) == val)
                ++start;
            return Slot::make_span(sp.space, sp.ptr_id, sp.ptr_off + start * 4u, sp.elem_count - start, 4);
        }
        case ServiceKind::BinPrimRevSpanU32: {
            const Slot& src = args.at(0);
            const Slot& dst = args.at(1);
            if (src.elem_count > dst.elem_count)
                throw_managed("System.ArgumentException", {}, u"destination", caller_img, caller, site ? site->il : 0);
            std::vector<uint32_t> tmp(src.elem_count);
            for (uint32_t i = 0; i < src.elem_count; ++i) {
                const uint32_t w = read_space_u32(src.space, src.ptr_id, src.ptr_off + i * 4u, src.ptr_limit);
                tmp[i] = ((w & 0xffu) << 24) | ((w & 0xff00u) << 8) |
                         ((w >> 8) & 0xff00u) | ((w >> 24) & 0xffu);
            }
            for (uint32_t i = 0; i < src.elem_count; ++i)
                write_space_u32(dst.space, dst.ptr_id, dst.ptr_off + i * 4u, dst.ptr_limit, tmp[i]);
            return {};
        }
        case ServiceKind::MemoryMarshalGetRef: {
            const Slot& sp = args.at(0);
            require(sp.kind == VKind::Span, "invalid MemoryMarshal.GetReference");
            const uint8_t s = sp.stride ? sp.stride : st;
            return Slot::make_ptr(sp.space, sp.ptr_id, sp.ptr_local, sp.ptr_slot, sp.ptr_off, sp.ptr_limit, s);
        }
        case ServiceKind::MemoryMarshalAsBytes: {
            const Slot& sp = args.at(0);
            require(sp.kind == VKind::Span, "invalid MemoryMarshal.AsBytes");
            const uint8_t s = sp.stride ? sp.stride : 4;
            return Slot::make_span(sp.space, sp.ptr_id, sp.ptr_off, sp.elem_count * s, 1);
        }
        case ServiceKind::MemoryMarshalWriteU32: {
            const Slot& sp = args.at(0);
            require(sp.kind == VKind::Span && args.at(1).kind == VKind::Ptr, "invalid MemoryMarshal.Write");
            if (sp.elem_count < 4u)
                throw_managed("System.ArgumentOutOfRangeException", {}, u"destination",
                              caller_img, caller, site ? site->il : 0);
            const uint32_t val = static_cast<uint32_t>(read_ptr_scalar(args.at(1), 4));
            write_space_u32(sp.space, sp.ptr_id, sp.ptr_off, sp.ptr_limit, val);
            return {};
        }
        case ServiceKind::UnsafeAdd: {
            Slot p = args.at(0);
            require(p.kind == VKind::Ptr, "invalid Unsafe.Add");
            const int64_t count = args.at(1).kind == VKind::I32 ? int64_t{to_i32(args.at(1).u64)}
                                                                : to_i64(args.at(1).u64);
            const uint8_t s = st ? st : p.stride;
            const int64_t next = static_cast<int64_t>(p.ptr_off) + count * static_cast<int64_t>(s);
            require(next >= 0 && static_cast<uint64_t>(next) <= p.ptr_limit, "Unsafe.Add out of range");
            p.ptr_off = static_cast<uint32_t>(next);
            return p;
        }
        case ServiceKind::UnsafeSubtract: {
            Slot p = args.at(0);
            require(p.kind == VKind::Ptr, "invalid Unsafe.Subtract");
            const int64_t count = args.at(1).kind == VKind::I32 ? int64_t{to_i32(args.at(1).u64)}
                                                                : to_i64(args.at(1).u64);
            const uint8_t s = st ? st : p.stride;
            const int64_t next = static_cast<int64_t>(p.ptr_off) - count * static_cast<int64_t>(s);
            require(next >= 0 && static_cast<uint64_t>(next) <= p.ptr_limit, "Unsafe.Subtract out of range");
            p.ptr_off = static_cast<uint32_t>(next);
            return p;
        }
        case ServiceKind::UnsafeByteOffset: {
            const Slot& a = args.at(0);
            const Slot& b = args.at(1);
            require(a.kind == VKind::Ptr && b.kind == VKind::Ptr &&
                    a.space == b.space && a.ptr_id == b.ptr_id, "invalid Unsafe.ByteOffset");
            const int64_t diff = static_cast<int64_t>(b.ptr_off) - static_cast<int64_t>(a.ptr_off);
            return Slot::make_native(static_cast<uint64_t>(diff));
        }
        case ServiceKind::UnsafeIsAddrLessThan: {
            const Slot& a = args.at(0);
            const Slot& b = args.at(1);
            require(a.kind == VKind::Ptr && b.kind == VKind::Ptr &&
                    a.space == b.space && a.ptr_id == b.ptr_id, "invalid Unsafe.IsAddressLessThan");
            return Slot::make_i32(a.ptr_off < b.ptr_off ? 1u : 0u);
        }
        case ServiceKind::UnsafeReadUnaligned: {
            const Slot& p = args.at(0);
            require(p.kind == VKind::Ptr, "invalid Unsafe.ReadUnaligned");
            return Slot::make_i32(static_cast<uint32_t>(read_ptr_scalar(p, 4)));
        }
        case ServiceKind::CtorOverflow0: {
            const uint32_t id = static_cast<uint32_t>(exceptions.size());
            exceptions.push_back({"System.OverflowException", core_resource(u"Arg_OverflowException"), {},
                                  default_hresult("System.OverflowException")});
            Slot e; e.kind = VKind::Exception; e.u64 = id; return e;
        }
        case ServiceKind::CtorOverflow1: {
            const uint32_t id = static_cast<uint32_t>(exceptions.size());
            exceptions.push_back({"System.OverflowException", get_string(args.at(0)), {},
                                  default_hresult("System.OverflowException")});
            Slot e; e.kind = VKind::Exception; e.u64 = id; return e;
        }
        case ServiceKind::CtorArg2: {
            const uint32_t id = static_cast<uint32_t>(exceptions.size());
            exceptions.push_back({"System.ArgumentException", get_string(args.at(0)), get_string(args.at(1)),
                                  default_hresult("System.ArgumentException")});
            Slot e; e.kind = VKind::Exception; e.u64 = id; return e;
        }
        case ServiceKind::CtorArgNull1: {
            const uint32_t id = static_cast<uint32_t>(exceptions.size());
            exceptions.push_back({"System.ArgumentNullException", core_resource(u"ArgumentNull_Generic"),
                                  get_string(args.at(0)), default_hresult("System.ArgumentNullException")});
            Slot e; e.kind = VKind::Exception; e.u64 = id; return e;
        }
        case ServiceKind::CtorArgOor1: {
            const uint32_t id = static_cast<uint32_t>(exceptions.size());
            exceptions.push_back({"System.ArgumentOutOfRangeException",
                                  core_resource(u"Arg_ArgumentOutOfRangeException"),
                                  get_string(args.at(0)), default_hresult("System.ArgumentOutOfRangeException")});
            Slot e; e.kind = VKind::Exception; e.u64 = id; return e;
        }
        case ServiceKind::CtorArgOor2: {
            const uint32_t id = static_cast<uint32_t>(exceptions.size());
            exceptions.push_back({"System.ArgumentOutOfRangeException", get_string(args.at(1)),
                                  get_string(args.at(0)), default_hresult("System.ArgumentOutOfRangeException")});
            Slot e; e.kind = VKind::Exception; e.u64 = id; return e;
        }
        case ServiceKind::CtorArgOor3: {
            const uint32_t id = static_cast<uint32_t>(exceptions.size());
            const bool has_actual = args.at(1).kind == VKind::BoxedI32;
            const int32_t actual = has_actual ? to_i32(args.at(1).u64) : 0;
            exceptions.push_back({"System.ArgumentOutOfRangeException", get_string(args.at(2)),
                                  get_string(args.at(0)), default_hresult("System.ArgumentOutOfRangeException"),
                                  has_actual, actual});
            Slot e; e.kind = VKind::Exception; e.u64 = id; return e;
        }
        default:
            throw metadata::ParseError{5, 0, "unexpected service call in BigInteger"};
        }
    }

    Slot exec_frame(const Body& body, std::vector<Slot> args, uint8_t frame_stride) {
        const uint32_t depth = static_cast<uint32_t>(frames.size()) + 1;
        if (depth > options.max_depth || depth > max_depth)
            throw metadata::ParseError{7, 0, "BigInteger call depth limit"};
        const uint32_t frame_idx = static_cast<uint32_t>(frames.size());
        frames.emplace_back();
        struct PopFrame {
            std::deque<ExecFrame>& stack;
            ~PopFrame() { stack.pop_back(); }
        } pop_guard{frames};

        auto& frame = frames.back();
        frame.body = &body;
        frame.stride = frame_stride;
        require(args.size() == body.args.size(), "BigInteger argument count mismatch");
        frame.args = std::move(args);
        frame.locals.resize(body.locals.size());
        for (size_t i = 0; i < body.locals.size(); ++i) {
            frame.locals[i].kind = body.locals[i].kind;
            frame.locals[i].stride = body.locals[i].stride;
            if (body.locals[i].kind == VKind::String) frame.locals[i].u64 = UINT32_MAX;
        }

        const auto& code = body.fn.code;
        const auto& ops = body.ops;
        const Method* method = body.fn.method;
        const Image* cur_img = body.fn.origin;

        const auto push = [&](const Slot& v) {
            require(frame.sp < method->max_stack && frame.sp < max_stack_depth, "BigInteger stack overflow");
            frame.stack[frame.sp++] = v;
        };
        const auto pop = [&]() -> Slot {
            require(frame.sp != 0, "BigInteger stack underflow");
            return frame.stack[--frame.sp];
        };
        const auto addr_of = [&](bool is_local, uint32_t idx) -> Slot {
            const auto& vec = is_local ? frame.locals : frame.args;
            require(idx < vec.size(), "BigInteger variable address out of range");
            const auto& v = vec[idx];
            const uint32_t lim = v.kind == VKind::HashState ? 32u :
                                 v.kind == VKind::I64 || v.kind == VKind::NativeInt || v.kind == VKind::RangeVal ? 8u : 4u;
            return Slot::make_ptr(Space::Frame, frame_idx, is_local, idx, 0, lim, v.stride ? v.stride : 4);
        };

        auto find_enclosing_finally = [&](uint32_t cur_pc, uint32_t target_pc) -> const EhRegion* {
            for (const auto& h : body.handlers) {
                if (h.kind == 2 && cur_pc >= h.try_begin && cur_pc < h.try_end &&
                    (target_pc < h.try_begin || target_pc >= h.try_end))
                    return &h;
            }
            return nullptr;
        };

        uint32_t pc = 0;
        for (;;) {
            require(pc < code.size(), "BigInteger IL fell off method");
            const auto& ins = code[pc];
            const auto& op = ops[pc];
            result.execution.image = cur_img;
            result.execution.method = method;
            result.execution.il_offset = ins.il;
            if (result.execution.steps >= options.budget)
                throw metadata::ParseError{7, 0, "BigInteger step limit"};
            ++result.execution.steps;

            bool jumped = false;
            uint32_t next_pc = pc + 1;
            try {
                switch (ins.op) {
                case 0x00: break;
                case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e:
                    push(frame.args.at(ins.operand));
                    break;
                case 0x0f:
                    push(addr_of(false, ins.operand));
                    break;
                case 0x10:
                    frame.args.at(ins.operand) = pop();
                    break;
                case 0x06: case 0x07: case 0x08: case 0x09: case 0x11:
                    push(frame.locals.at(ins.operand));
                    break;
                case 0x12:
                    push(addr_of(true, ins.operand));
                    break;
                case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13:
                    frame.locals.at(ins.operand) = pop();
                    break;
                case 0x14: {
                    Slot n; n.kind = VKind::ObjectRef; n.u64 = 0;
                    push(n);
                    break;
                }
                case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b:
                case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20:
                    push(Slot::make_i32(ins.operand));
                    break;
                case 0x21:
                    push(Slot::make_i64(ins.wide));
                    break;
                case 0x25: {
                    require(frame.sp != 0, "BigInteger dup underflow");
                    const Slot top = frame.stack[frame.sp - 1];
                    push(top);
                    break;
                }
                case 0x26:
                    (void)pop();
                    break;
                case 0x2a: {
                    Slot ret{};
                    if (body.result.kind != VKind::Void) ret = pop();
                    require(frame.sp == 0, "unbalanced BigInteger return stack");
                    return ret;
                }
                case 0x2b: case 0x38:
                    next_pc = ins.target; jumped = true; break;
                case 0x2c: case 0x39: case 0x2d: case 0x3a: {
                    const Slot c = pop();
                    bool nz = false;
                    if (c.kind == VKind::String) nz = c.u64 != UINT32_MAX;
                    else if (c.kind == VKind::BoxedBig || c.kind == VKind::BoxedI32 ||
                             c.kind == VKind::ResManager || c.kind == VKind::ArrayPool) nz = true;
                    else if (c.kind == VKind::I32) nz = static_cast<uint32_t>(c.u64) != 0;
                    else nz = c.u64 != 0;
                    if (nz == (ins.op == 0x2d || ins.op == 0x3a)) { next_pc = ins.target; jumped = true; }
                    break;
                }
                case 0x2e: case 0x3b: case 0x2f: case 0x3c: case 0x30: case 0x3d:
                case 0x31: case 0x3e: case 0x32: case 0x3f: case 0x33: case 0x40:
                case 0x34: case 0x41: case 0x35: case 0x42: case 0x36: case 0x43:
                case 0x37: case 0x44: {
                    const Slot b = pop();
                    const Slot a = pop();
                    const bool is_ref = (a.kind == VKind::UIntArray || a.kind == VKind::ByteArray ||
                                         a.kind == VKind::ObjectRef || a.kind == VKind::String ||
                                         b.kind == VKind::ObjectRef);
                    if (is_ref && (ins.op == 0x2e || ins.op == 0x3b || ins.op == 0x33 || ins.op == 0x40)) {
                        const uint64_t va = a.kind == VKind::String && a.u64 == UINT32_MAX ? 0ull : a.u64;
                        const uint64_t vb = b.kind == VKind::String && b.u64 == UINT32_MAX ? 0ull : b.u64;
                        const bool eq = va == vb;
                        if (eq == (ins.op == 0x2e || ins.op == 0x3b)) { next_pc = ins.target; jumped = true; }
                        break;
                    }
                    const bool both_i32 = a.kind == VKind::I32 && b.kind == VKind::I32;
                    const bool both_i64 = a.kind == VKind::I64 && b.kind == VKind::I64;
                    const bool nat_mix = (a.kind == VKind::NativeInt || a.kind == VKind::I32) &&
                                         (b.kind == VKind::NativeInt || b.kind == VKind::I32) &&
                                         (a.kind == VKind::NativeInt || b.kind == VKind::NativeInt);
                    require(both_i32 || both_i64 || nat_mix, "BigInteger branch operand mismatch");
                    const uint64_t ua = a.kind == VKind::I32 ? static_cast<uint32_t>(a.u64) : a.u64;
                    const uint64_t ub = b.kind == VKind::I32 ? static_cast<uint32_t>(b.u64) : b.u64;
                    const int64_t sa = a.kind == VKind::I32 ? int64_t{to_i32(a.u64)} : to_i64(a.u64);
                    const int64_t sb = b.kind == VKind::I32 ? int64_t{to_i32(b.u64)} : to_i64(b.u64);
                    bool take = false;
                    switch (ins.op) {
                    case 0x2e: case 0x3b: take = nat_mix ? (sa == sb) : (ua == ub); break;
                    case 0x2f: case 0x3c: take = sa >= sb; break;
                    case 0x30: case 0x3d: take = sa > sb; break;
                    case 0x31: case 0x3e: take = sa <= sb; break;
                    case 0x32: case 0x3f: take = sa < sb; break;
                    case 0x33: case 0x40: take = nat_mix ? (sa != sb) : (ua != ub); break;
                    case 0x34: case 0x41: take = ua >= ub; break;
                    case 0x35: case 0x42: take = ua > ub; break;
                    case 0x36: case 0x43: take = ua <= ub; break;
                    case 0x37: case 0x44: take = ua < ub; break;
                    default: break;
                    }
                    if (take) { next_pc = ins.target; jumped = true; }
                    break;
                }
                case 0x45: {
                    const Slot idx = pop();
                    require(idx.kind == VKind::I32, "invalid switch index");
                    const uint32_t u = static_cast<uint32_t>(idx.u64);
                    if (u < ins.targets.size()) { next_pc = ins.targets[u]; jumped = true; }
                    break;
                }
                case 0xfe01: case 0xfe02: case 0xfe03: case 0xfe04: case 0xfe05: {
                    const Slot b = pop();
                    const Slot a = pop();
                    if ((ins.op == 0xfe01 || ins.op == 0xfe03) &&
                        (a.kind == VKind::UIntArray || a.kind == VKind::ByteArray ||
                         a.kind == VKind::ObjectRef || a.kind == VKind::String ||
                         b.kind == VKind::ObjectRef)) {
                        const uint64_t va = a.kind == VKind::String && a.u64 == UINT32_MAX ? 0ull : a.u64;
                        const uint64_t vb = b.kind == VKind::String && b.u64 == UINT32_MAX ? 0ull : b.u64;
                        const bool res = ins.op == 0xfe01 ? (va == vb) : (va > vb);
                        push(Slot::make_i32(res ? 1u : 0u));
                        break;
                    }
                    const bool both_i32 = a.kind == VKind::I32 && b.kind == VKind::I32;
                    const bool both_i64 = a.kind == VKind::I64 && b.kind == VKind::I64;
                    const bool nat_mix = (a.kind == VKind::NativeInt || a.kind == VKind::I32) &&
                                         (b.kind == VKind::NativeInt || b.kind == VKind::I32) &&
                                         (a.kind == VKind::NativeInt || b.kind == VKind::NativeInt);
                    require(both_i32 || both_i64 || nat_mix, "BigInteger compare operand mismatch");
                    const uint64_t ua = a.kind == VKind::I32 ? static_cast<uint32_t>(a.u64) : a.u64;
                    const uint64_t ub = b.kind == VKind::I32 ? static_cast<uint32_t>(b.u64) : b.u64;
                    const int64_t sa = a.kind == VKind::I32 ? int64_t{to_i32(a.u64)} : to_i64(a.u64);
                    const int64_t sb = b.kind == VKind::I32 ? int64_t{to_i32(b.u64)} : to_i64(b.u64);
                    bool res = false;
                    if (ins.op == 0xfe01) res = nat_mix ? (sa == sb) : (ua == ub);
                    else if (ins.op == 0xfe02) res = sa > sb;
                    else if (ins.op == 0xfe03) res = ua > ub;
                    else if (ins.op == 0xfe04) res = sa < sb;
                    else res = ua < ub;
                    push(Slot::make_i32(res ? 1u : 0u));
                    break;
                }
                case 0x47:
                    push(Slot::make_i32(static_cast<uint32_t>(read_ptr_scalar(pop(), 1))));
                    break;
                case 0x4a: case 0x4b:
                    push(Slot::make_i32(static_cast<uint32_t>(read_ptr_scalar(pop(), 4))));
                    break;
                case 0x4c:
                    push(Slot::make_i64(read_ptr_scalar(pop(), 8)));
                    break;
                case 0x52: {
                    const Slot val = pop(); const Slot ptr = pop();
                    write_ptr_scalar(ptr, 1, static_cast<uint8_t>(val.u64));
                    break;
                }
                case 0x54: {
                    const Slot val = pop(); const Slot ptr = pop();
                    write_ptr_scalar(ptr, 4, static_cast<uint32_t>(val.u64));
                    break;
                }
                case 0x55: {
                    const Slot val = pop(); const Slot ptr = pop();
                    write_ptr_scalar(ptr, 8, val.u64);
                    break;
                }
                case 0x58: { // add
                    const Slot b = pop(); const Slot a = pop();
                    auto is_off = [](VKind k) { return k == VKind::I32 || k == VKind::NativeInt; };
                    if (a.kind == VKind::Ptr && is_off(b.kind)) {
                        Slot out = a;
                        const int64_t d = b.kind == VKind::NativeInt ? to_i64(b.u64) : int64_t{to_i32(b.u64)};
                        const int64_t n = static_cast<int64_t>(out.ptr_off) + d;
                        require(n >= 0 && static_cast<uint64_t>(n) <= out.ptr_limit, "pointer add out of range");
                        out.ptr_off = static_cast<uint32_t>(n);
                        push(out);
                    } else if (a.kind == VKind::I32 && b.kind == VKind::I32) {
                        push(Slot::make_i32(static_cast<uint32_t>(a.u64) + static_cast<uint32_t>(b.u64)));
                    } else if (a.kind == VKind::I64 && b.kind == VKind::I64) {
                        push(Slot::make_i64(a.u64 + b.u64));
                    } else if (is_off(a.kind) && is_off(b.kind)) {
                        const uint64_t x = a.kind == VKind::NativeInt ? a.u64 : static_cast<uint64_t>(int64_t{to_i32(a.u64)});
                        const uint64_t y = b.kind == VKind::NativeInt ? b.u64 : static_cast<uint64_t>(int64_t{to_i32(b.u64)});
                        push(Slot::make_native(x + y));
                    } else throw metadata::ParseError{3, 0, "invalid add operands in BigInteger"};
                    break;
                }
                case 0xd6: case 0xd8: case 0xda: { // add.ovf / mul.ovf / sub.ovf
                    const Slot b = pop(); const Slot a = pop();
                    if (a.kind == VKind::I32 && b.kind == VKind::I32) {
                        const int64_t x = to_i32(a.u64), y = to_i32(b.u64);
                        const int64_t r = ins.op == 0xd6 ? x + y : ins.op == 0xda ? x - y : x * y;
                        if (r < INT32_MIN || r > INT32_MAX)
                            throw_managed("System.OverflowException", {}, {}, cur_img, method, ins.il);
                        push(Slot::make_i32(static_cast<uint32_t>(static_cast<int32_t>(r))));
                    } else if (a.kind == VKind::I64 && b.kind == VKind::I64) {
                        const int64_t x = to_i64(a.u64), y = to_i64(b.u64);
                        bool ovf = false;
                        int64_t r = 0;
                        if (ins.op == 0xd6) {
                            ovf = (y > 0 && x > INT64_MAX - y) || (y < 0 && x < INT64_MIN - y);
                            r = ovf ? 0 : x + y;
                        } else if (ins.op == 0xda) {
                            ovf = (y < 0 && x > INT64_MAX + y) || (y > 0 && x < INT64_MIN + y);
                            r = ovf ? 0 : x - y;
                        } else {
                            if (x != 0 && y != 0) {
                                if (x == -1 && y == INT64_MIN) ovf = true;
                                else if (y == -1 && x == INT64_MIN) ovf = true;
                                else {
                                    const uint64_t ax = x < 0 ? 0ull - static_cast<uint64_t>(x) : static_cast<uint64_t>(x);
                                    const uint64_t ay = y < 0 ? 0ull - static_cast<uint64_t>(y) : static_cast<uint64_t>(y);
                                    const uint64_t lim = ((x < 0) != (y < 0)) ? (uint64_t{1} << 63) : ((uint64_t{1} << 63) - 1);
                                    ovf = ax > lim / ay;
                                }
                            }
                            r = ovf ? 0 : static_cast<int64_t>(static_cast<uint64_t>(x) * static_cast<uint64_t>(y));
                        }
                        if (ovf) throw_managed("System.OverflowException", {}, {}, cur_img, method, ins.il);
                        push(Slot::make_i64(static_cast<uint64_t>(r)));
                    } else throw metadata::ParseError{3, 0, "invalid checked arithmetic operands"};
                    break;
                }
                case 0x59: case 0x5a: case 0x5b: case 0x5c: case 0x5d: case 0x5e:
                case 0x5f: case 0x60: case 0x61: {
                    const Slot b = pop(); const Slot a = pop();
                    const bool both_i32 = a.kind == VKind::I32 && b.kind == VKind::I32;
                    const bool both_i64 = a.kind == VKind::I64 && b.kind == VKind::I64;
                    const bool nat_mix = (a.kind == VKind::NativeInt || a.kind == VKind::I32) &&
                                         (b.kind == VKind::NativeInt || b.kind == VKind::I32) &&
                                         (a.kind == VKind::NativeInt || b.kind == VKind::NativeInt);
                    require(both_i32 || both_i64 || nat_mix, "invalid binary integer operands in BigInteger");
                    if (both_i32) {
                        const uint32_t ux = static_cast<uint32_t>(a.u64), uy = static_cast<uint32_t>(b.u64);
                        const int32_t sx = to_i32(a.u64), sy = to_i32(b.u64);
                        uint32_t r = 0;
                        switch (ins.op) {
                        case 0x59: r = ux - uy; break;
                        case 0x5a: r = ux * uy; break;
                        case 0x5b:
                            if (sy == 0) throw_managed("System.DivideByZeroException", {}, {}, cur_img, method, ins.il);
                            if (sx == INT32_MIN && sy == -1) throw_managed("System.OverflowException", {}, {}, cur_img, method, ins.il);
                            r = static_cast<uint32_t>(sx / sy);
                            break;
                        case 0x5c:
                            if (uy == 0) throw_managed("System.DivideByZeroException", {}, {}, cur_img, method, ins.il);
                            r = ux / uy;
                            break;
                        case 0x5d:
                            if (sy == 0) throw_managed("System.DivideByZeroException", {}, {}, cur_img, method, ins.il);
                            if (sx == INT32_MIN && sy == -1) throw_managed("System.OverflowException", {}, {}, cur_img, method, ins.il);
                            r = static_cast<uint32_t>(sx % sy);
                            break;
                        case 0x5e:
                            if (uy == 0) throw_managed("System.DivideByZeroException", {}, {}, cur_img, method, ins.il);
                            r = ux % uy;
                            break;
                        case 0x5f: r = ux & uy; break;
                        case 0x60: r = ux | uy; break;
                        default: r = ux ^ uy; break;
                        }
                        push(Slot::make_i32(r));
                    } else {
                        const bool uns = ins.op == 0x5c || ins.op == 0x5e;
                        const uint64_t ux = a.kind == VKind::I32
                            ? (uns ? uint64_t{static_cast<uint32_t>(a.u64)} : static_cast<uint64_t>(int64_t{to_i32(a.u64)}))
                            : a.u64;
                        const uint64_t uy = b.kind == VKind::I32
                            ? (uns ? uint64_t{static_cast<uint32_t>(b.u64)} : static_cast<uint64_t>(int64_t{to_i32(b.u64)}))
                            : b.u64;
                        const int64_t sx = to_i64(ux), sy = to_i64(uy);
                        uint64_t r = 0;
                        switch (ins.op) {
                        case 0x59: r = ux - uy; break;
                        case 0x5a: r = ux * uy; break;
                        case 0x5b:
                            if (sy == 0) throw_managed("System.DivideByZeroException", {}, {}, cur_img, method, ins.il);
                            if (sx == INT64_MIN && sy == -1) throw_managed("System.OverflowException", {}, {}, cur_img, method, ins.il);
                            r = static_cast<uint64_t>(sx / sy);
                            break;
                        case 0x5c:
                            if (uy == 0) throw_managed("System.DivideByZeroException", {}, {}, cur_img, method, ins.il);
                            r = ux / uy;
                            break;
                        case 0x5d:
                            if (sy == 0) throw_managed("System.DivideByZeroException", {}, {}, cur_img, method, ins.il);
                            if (sx == INT64_MIN && sy == -1) throw_managed("System.OverflowException", {}, {}, cur_img, method, ins.il);
                            r = static_cast<uint64_t>(sx % sy);
                            break;
                        case 0x5e:
                            if (uy == 0) throw_managed("System.DivideByZeroException", {}, {}, cur_img, method, ins.il);
                            r = ux % uy;
                            break;
                        case 0x5f: r = ux & uy; break;
                        case 0x60: r = ux | uy; break;
                        default: r = ux ^ uy; break;
                        }
                        push(nat_mix ? Slot::make_native(r) : Slot::make_i64(r));
                    }
                    break;
                }
                case 0x62: case 0x63: case 0x64: {
                    const Slot sh = pop(); const Slot a = pop();
                    if (a.kind == VKind::I32) {
                        const uint32_t u = static_cast<uint32_t>(a.u64);
                        const uint32_t s = static_cast<uint32_t>(sh.u64) & 31u;
                        uint32_t r = ins.op == 0x62 ? (u << s) : ins.op == 0x64 ? (u >> s)
                                     : ((u >> s) | ((u & 0x80000000u) && s ? (~0u << (32u - s)) : 0u));
                        push(Slot::make_i32(r));
                    } else if (a.kind == VKind::I64 || a.kind == VKind::NativeInt) {
                        const uint64_t u = a.u64;
                        const uint32_t s = static_cast<uint32_t>(sh.u64) & 63u;
                        uint64_t r = ins.op == 0x62 ? (u << s) : ins.op == 0x64 ? (u >> s)
                                     : ((u >> s) | ((u & (uint64_t{1} << 63)) && s ? (~uint64_t{0} << (64u - s)) : 0ull));
                        push(a.kind == VKind::NativeInt ? Slot::make_native(r) : Slot::make_i64(r));
                    } else throw metadata::ParseError{3, 0, "invalid shift value"};
                    break;
                }
                case 0x65: {
                    const Slot a = pop();
                    if (a.kind == VKind::I32) push(Slot::make_i32(0u - static_cast<uint32_t>(a.u64)));
                    else if (a.kind == VKind::I64) push(Slot::make_i64(0ull - a.u64));
                    else if (a.kind == VKind::NativeInt) push(Slot::make_native(0ull - a.u64));
                    else throw metadata::ParseError{3, 0, "invalid neg operand"};
                    break;
                }
                case 0x66: {
                    const Slot a = pop();
                    if (a.kind == VKind::I32) push(Slot::make_i32(~static_cast<uint32_t>(a.u64)));
                    else if (a.kind == VKind::I64) push(Slot::make_i64(~a.u64));
                    else if (a.kind == VKind::NativeInt) push(Slot::make_native(~a.u64));
                    else throw metadata::ParseError{3, 0, "invalid not operand"};
                    break;
                }
                case 0x67: {
                    const Slot a = pop();
                    const uint8_t b = static_cast<uint8_t>(a.u64 & 0xffu);
                    push(Slot::make_i32(b < 128u ? b : (0xffffff00u | b)));
                    break;
                }
                case 0xd2:
                    push(Slot::make_i32(static_cast<uint32_t>(pop().u64 & 0xffu)));
                    break;
                case 0x69: case 0x6d:
                    push(Slot::make_i32(static_cast<uint32_t>(pop().u64)));
                    break;
                case 0x6a: {
                    const Slot a = pop();
                    push(Slot::make_i64(a.kind == VKind::I32 ? static_cast<uint64_t>(int64_t{to_i32(a.u64)}) : a.u64));
                    break;
                }
                case 0x6e: {
                    const Slot a = pop();
                    push(Slot::make_i64(a.kind == VKind::I32 ? uint64_t{static_cast<uint32_t>(a.u64)} : a.u64));
                    break;
                }
                case 0xd3: {
                    const Slot a = pop();
                    if (a.kind == VKind::Ptr) push(a);
                    else push(Slot::make_native(a.kind == VKind::I32 ? static_cast<uint64_t>(int64_t{to_i32(a.u64)}) : a.u64));
                    break;
                }
                case 0xe0: {
                    const Slot a = pop();
                    if (a.kind == VKind::Ptr) push(a);
                    else push(Slot::make_native(a.kind == VKind::I32 ? uint64_t{static_cast<uint32_t>(a.u64)} : a.u64));
                    break;
                }
                case 0x72: {
                    Slot s; s.kind = VKind::String;
                    s.u64 = intern_string(prog.user_strings.at(op.string_id));
                    push(s);
                    break;
                }
                case 0xd0: {
                    Slot th; th.kind = VKind::TypeHandle; th.u64 = op.type_token;
                    push(th);
                    break;
                }
                case 0x8c: { // box !!0 (int32)
                    const Slot v = pop();
                    Slot b; b.kind = VKind::BoxedI32; b.u64 = static_cast<uint32_t>(v.u64);
                    push(b);
                    break;
                }
                case 0x75: { // isinst BigInteger
                    const Slot v = pop();
                    if (v.kind == VKind::BoxedBig) push(v);
                    else { Slot n; n.kind = VKind::ObjectRef; n.u64 = 0; push(n); }
                    break;
                }
                case 0xa5: { // unbox.any BigInteger
                    const Slot v = pop();
                    if (v.kind != VKind::BoxedBig)
                        throw_managed("System.InvalidCastException", {}, {}, cur_img, method, ins.il);
                    push(Slot::make_big(v.big));
                    break;
                }
                case 0xfe0f: { // localloc
                    const Slot sz = pop();
                    const uint64_t n = sz.kind == VKind::I32 ? uint64_t{static_cast<uint32_t>(sz.u64)} : sz.u64;
                    if (n > max_localloc_single || total_localloc > max_localloc_total - static_cast<uint32_t>(n))
                        throw metadata::ParseError{7, 0, "BigInteger localloc limit"};
                    const uint32_t bid = static_cast<uint32_t>(localloc_bufs.size());
                    localloc_bufs.emplace_back(static_cast<size_t>(n), uint8_t{0});
                    total_localloc += static_cast<uint32_t>(n);
                    push(Slot::make_ptr(Space::Localloc, bid, false, 0, 0, static_cast<uint32_t>(n), 1));
                    break;
                }
                case 0x8d: { // newarr UInt32 / Byte
                    const Slot len = pop();
                    const int32_t n = to_i32(len.u64);
                    if (op.type_kind == VKind::UIntArray) push(Slot::make_uint_arr(alloc_uint_array(n)));
                    else push(Slot::make_byte_arr(alloc_byte_array(n)));
                    break;
                }
                case 0x8e: { // ldlen
                    const Slot arr = pop();
                    if (arr.kind == VKind::UIntArray) push(Slot::make_native(uint_array_len(static_cast<uint32_t>(arr.u64))));
                    else if (arr.kind == VKind::ByteArray) push(Slot::make_native(bytes.size(static_cast<uint32_t>(arr.u64))));
                    else throw metadata::ParseError{3, 0, "invalid ldlen operand"};
                    break;
                }
                case 0x91: { // ldelem.u1
                    const Slot idx = pop(); const Slot arr = pop();
                    require(arr.kind == VKind::ByteArray && arr.u64 != 0, "invalid ldelem.u1");
                    const uint32_t i = static_cast<uint32_t>(idx.u64);
                    if (i >= bytes.size(static_cast<uint32_t>(arr.u64)))
                        throw_managed("System.IndexOutOfRangeException", {}, {}, cur_img, method, ins.il);
                    push(Slot::make_i32(bytes.read(static_cast<uint32_t>(arr.u64), i)));
                    break;
                }
                case 0x94: case 0x95: { // ldelem.i4 / ldelem.u4
                    const Slot idx = pop(); const Slot arr = pop();
                    require(arr.kind == VKind::UIntArray && arr.u64 != 0, "invalid ldelem.u4");
                    const uint32_t i = static_cast<uint32_t>(idx.u64);
                    if (i >= uint_array_len(static_cast<uint32_t>(arr.u64)))
                        throw_managed("System.IndexOutOfRangeException", {}, {}, cur_img, method, ins.il);
                    push(Slot::make_i32(read_uint_elem(static_cast<uint32_t>(arr.u64), i)));
                    break;
                }
                case 0x9c: { // stelem.i1
                    const Slot val = pop(); const Slot idx = pop(); const Slot arr = pop();
                    require(arr.kind == VKind::ByteArray && arr.u64 != 0, "invalid stelem.i1");
                    const uint32_t i = static_cast<uint32_t>(idx.u64);
                    if (i >= bytes.size(static_cast<uint32_t>(arr.u64)))
                        throw_managed("System.IndexOutOfRangeException", {}, {}, cur_img, method, ins.il);
                    bytes.write(static_cast<uint32_t>(arr.u64), i, static_cast<uint8_t>(val.u64));
                    break;
                }
                case 0x9e: { // stelem.i4
                    const Slot val = pop(); const Slot idx = pop(); const Slot arr = pop();
                    require(arr.kind == VKind::UIntArray && arr.u64 != 0, "invalid stelem.i4");
                    const uint32_t i = static_cast<uint32_t>(idx.u64);
                    if (i >= uint_array_len(static_cast<uint32_t>(arr.u64)))
                        throw_managed("System.IndexOutOfRangeException", {}, {}, cur_img, method, ins.il);
                    write_uint_elem(static_cast<uint32_t>(arr.u64), i, static_cast<uint32_t>(val.u64));
                    break;
                }
                case 0x71: { // ldobj
                    const Slot ptr = pop();
                    require(ptr.kind == VKind::Ptr && ptr.space == Space::Frame, "invalid ldobj ptr");
                    push(deref_frame(ptr));
                    break;
                }
                case 0x81: { // stobj
                    const Slot val = pop(); const Slot ptr = pop();
                    require(ptr.kind == VKind::Ptr, "invalid stobj ptr");
                    if (ptr.space == Space::OutBigInt) {
                        require(val.kind == VKind::BigInt, "expected BigInteger for out stobj");
                        result.out_big = val.big;
                        result.has_out_big = true;
                    } else {
                        deref_frame(ptr) = val;
                    }
                    break;
                }
                case 0xfe15: { // initobj
                    const Slot ptr = pop();
                    require(ptr.kind == VKind::Ptr, "invalid initobj ptr");
                    Slot zero{};
                    zero.kind = op.type_kind;
                    zero.stride = op.type_stride;
                    if (ptr.space == Space::OutBigInt) {
                        result.out_big = {};
                        result.has_out_big = true;
                    } else {
                        deref_frame(ptr) = zero;
                    }
                    break;
                }
                case 0x7b: { // ldfld
                    const Slot obj = pop();
                    const Slot& src = obj.kind == VKind::Ptr ? deref_frame(obj) : obj;
                    switch (op.field.kind) {
                    case FieldKind::BigSign:
                        require(src.kind == VKind::BigInt, "expected BigInt for _sign");
                        push(Slot::make_i32(static_cast<uint32_t>(src.big.sign)));
                        break;
                    case FieldKind::BigBits:
                        require(src.kind == VKind::BigInt, "expected BigInt for _bits");
                        push(Slot::make_uint_arr(src.big.bits_ref));
                        break;
                    case FieldKind::TupleItem1:
                        if (src.kind == VKind::TupleI32) push(Slot::make_i32(src.words[0]));
                        else if (src.kind == VKind::TupleBig) push(Slot::make_big(src.big));
                        else throw metadata::ParseError{3, 0, "invalid Tuple.Item1"};
                        break;
                    case FieldKind::TupleItem2:
                        if (src.kind == VKind::TupleI32) push(Slot::make_i32(src.words[1]));
                        else if (src.kind == VKind::TupleBig) push(Slot::make_big(src.big2));
                        else throw metadata::ParseError{3, 0, "invalid Tuple.Item2"};
                        break;
                    case FieldKind::HashWord:
                        require(src.kind == VKind::HashState, "expected HashState");
                        push(Slot::make_i32(src.words[op.field.index]));
                        break;
                    case FieldKind::IndexValue:
                        require(src.kind == VKind::IndexVal, "expected IndexVal");
                        push(Slot::make_i32(static_cast<uint32_t>(src.u64)));
                        break;
                    case FieldKind::RangeStart:
                    case FieldKind::RangeEnd: {
                        require(src.kind == VKind::RangeVal, "expected RangeVal");
                        Slot iv; iv.kind = VKind::IndexVal;
                        iv.u64 = src.words[op.field.index];
                        push(iv);
                        break;
                    }
                    case FieldKind::SpanRef:
                        require(src.kind == VKind::Span, "expected Span for _reference");
                        push(Slot::make_ptr(src.space, src.ptr_id, src.ptr_local, src.ptr_slot,
                                            src.ptr_off, src.ptr_limit, src.stride));
                        break;
                    case FieldKind::SpanLen:
                        require(src.kind == VKind::Span, "expected Span for _length");
                        push(Slot::make_i32(src.elem_count));
                        break;
                    default:
                        throw metadata::ParseError{3, 0, "unsupported ldfld in BigInteger"};
                    }
                    break;
                }
                case 0x7c: { // ldflda
                    const Slot obj = pop();
                    require(obj.kind == VKind::Ptr && obj.space == Space::Frame, "invalid ldflda receiver");
                    if (op.field.kind == FieldKind::HashWord) {
                        Slot p = obj;
                        p.ptr_off = static_cast<uint32_t>(op.field.index) * 4u;
                        p.ptr_limit = 32u;
                        push(p);
                    } else {
                        throw metadata::ParseError{3, 0, "unsupported ldflda in BigInteger"};
                    }
                    break;
                }
                case 0x7d: { // stfld
                    const Slot val = pop(); const Slot obj = pop();
                    require(obj.kind == VKind::Ptr && obj.space == Space::Frame, "invalid stfld receiver");
                    Slot& dst = deref_frame(obj);
                    switch (op.field.kind) {
                    case FieldKind::BigSign:
                        dst.kind = VKind::BigInt;
                        dst.big.sign = to_i32(val.u64);
                        break;
                    case FieldKind::BigBits:
                        dst.kind = VKind::BigInt;
                        dst.big.bits_ref = val.kind == VKind::ObjectRef ? 0u : static_cast<uint32_t>(val.u64);
                        break;
                    case FieldKind::HashWord:
                        dst.kind = VKind::HashState;
                        dst.words[op.field.index] = static_cast<uint32_t>(val.u64);
                        break;
                    case FieldKind::IndexValue:
                        dst.kind = VKind::IndexVal;
                        dst.u64 = static_cast<uint32_t>(val.u64);
                        break;
                    case FieldKind::RangeStart:
                    case FieldKind::RangeEnd:
                        dst.kind = VKind::RangeVal;
                        dst.words[op.field.index] = static_cast<uint32_t>(val.u64);
                        break;
                    case FieldKind::TupleItem1:
                        if (val.kind == VKind::BigInt) { dst.kind = VKind::TupleBig; dst.big = val.big; }
                        else { dst.kind = VKind::TupleI32; dst.words[0] = static_cast<uint32_t>(val.u64); }
                        break;
                    case FieldKind::TupleItem2:
                        if (val.kind == VKind::BigInt) { dst.kind = VKind::TupleBig; dst.big2 = val.big; }
                        else { dst.kind = VKind::TupleI32; dst.words[1] = static_cast<uint32_t>(val.u64); }
                        break;
                    default:
                        throw metadata::ParseError{3, 0, "unsupported stfld in BigInteger"};
                    }
                    break;
                }
                case 0x7e: { // ldsfld
                    switch (op.field.kind) {
                    case FieldKind::BigStatic:
                        push(Slot::make_big(read_bigint_static(op.field.token, cur_img, method, &ins)));
                        break;
                    case FieldKind::SrUsingKeys:
                        push(Slot::make_i32(0));
                        break;
                    case FieldKind::SrManager: {
                        Slot s;
                        if (res_manager_created) { s.kind = VKind::ResManager; s.u64 = prog.sr_resource_type; }
                        else { s.kind = VKind::ObjectRef; s.u64 = 0; }
                        push(s);
                        break;
                    }
                    case FieldKind::BitConvLittleEndian:
                        push(Slot::make_i32(1));
                        break;
                    case FieldKind::HashSeed:
                        push(Slot::make_i32(ensure_hash_seed(cur_img, method, &ins)));
                        break;
                    default:
                        throw metadata::ParseError{5, 0, "unsupported ldsfld in BigInteger"};
                    }
                    break;
                }
                case 0x7f: { // ldsflda (BitOperations.Log2DeBruijn FieldRVA)
                    require(op.field.kind == FieldKind::RvaBytes, "unsupported ldsflda in BigInteger");
                    push(Slot::make_ptr(Space::RvaTable, 0, false, 0, 0,
                                        static_cast<uint32_t>(prog.log2_debruijn.size()), 1));
                    break;
                }
                case 0x80: { // stsfld
                    const Slot val = pop();
                    if (op.field.kind == FieldKind::BigStatic) {
                        require(in_bigint_cctor && val.kind == VKind::BigInt, "unexpected BigInteger static write");
                        require(pending_bigint_statics.emplace(op.field.token, val.big).second,
                                "duplicate BigInteger..cctor write");
                    } else if (op.field.kind == FieldKind::SrManager) {
                        res_manager_created = (val.kind == VKind::ResManager);
                    } else if (op.field.kind == FieldKind::HashSeed) {
                        require(in_hashcode_cctor, "unexpected HashCode.s_seed write");
                        pending_hash_seed = static_cast<uint32_t>(val.u64);
                        has_pending_hash_seed = true;
                    } else {
                        throw metadata::ParseError{5, 0, "unsupported stsfld in BigInteger"};
                    }
                    break;
                }
                case 0x7a: { // throw
                    const Slot ex = pop();
                    require(ex.kind == VKind::Exception && ex.u64 < exceptions.size(), "invalid throw operand");
                    emit(cur_img, method, &ins, cur_img, method, "throw");
                    const auto& rec = exceptions[static_cast<size_t>(ex.u64)];
                    throw ManagedThrow{rec.reason, rec.message, rec.parameter, rec.hresult,
                                       cur_img, method, ins.il, rec.has_actual_i32, rec.actual_i32};
                }
                case 0xdd: case 0xde: { // leave / leave.s
                    frame.sp = 0;
                    const uint32_t target = ins.target;
                    if (const auto* fin = find_enclosing_finally(pc, target)) {
                        frame.eh_stack.push_back({false, target, fin->handler_end, {}});
                        next_pc = fin->handler_begin;
                    } else {
                        next_pc = target;
                    }
                    jumped = true;
                    break;
                }
                case 0xdc: { // endfinally
                    require(!frame.eh_stack.empty(), "unexpected endfinally");
                    const PendingEh done = std::move(frame.eh_stack.back());
                    frame.eh_stack.pop_back();
                    frame.sp = 0;
                    if (done.unwinding) {
                        // Continue searching outer handlers above done.handler_end
                        bool handled = false;
                        for (const auto& h : body.handlers) {
                            if (done.handler_end > h.try_begin && done.handler_end <= h.try_end) {
                                if (h.kind == 2) {
                                    frame.eh_stack.push_back({true, 0, h.handler_end, done.pending_throw});
                                    next_pc = h.handler_begin;
                                    jumped = true;
                                    handled = true;
                                    break;
                                }
                            }
                        }
                        if (!handled) throw done.pending_throw;
                    } else {
                        if (const auto* outer = find_enclosing_finally(done.handler_end - 1, done.leave_target)) {
                            frame.eh_stack.push_back({false, done.leave_target, outer->handler_end, {}});
                            next_pc = outer->handler_begin;
                        } else {
                            next_pc = done.leave_target;
                        }
                        jumped = true;
                    }
                    break;
                }
                case 0x28: case 0x6f: case 0x73: {
                    const auto& c = op.call;
                    if (c.service != ServiceKind::None) {
                        const Method* svc = prog.core_services.at(c.target.token);
                        uint32_t arity = svc->parameter_count;
                        if (ins.op != 0x73 && !(svc->flags & 0x10u)) ++arity;
                        std::vector<Slot> cargs(arity);
                        for (uint32_t i = arity; i > 0; --i) cargs[i - 1] = pop();
                        emit(cur_img, method, &ins, &prog.core.image, svc, "service");
                        const Slot out = run_service(c, cargs, frame.stride, cur_img, method, &ins);
                        if (out.kind != VKind::Void) push(out);
                        break;
                    }
                    const auto& callee = prog.bodies.at(c.target);
                    const Image* callee_img = callee.fn.origin;
                    if (c.is_value_ctor) {
                        const uint32_t explicit_n = static_cast<uint32_t>(callee.args.size()) - 1u;
                        std::vector<Slot> cargs(callee.args.size());
                        for (uint32_t i = explicit_n; i > 0; --i) cargs[i] = pop();
                        const uint32_t scratch_pos = static_cast<uint32_t>(frame.locals.size());
                        Slot init_slot{};
                        init_slot.kind = c.ctor_kind;
                        frame.locals.push_back(init_slot);
                        struct Trim { std::vector<Slot>& v; uint32_t n; ~Trim() { v.resize(n); } } trim{frame.locals, scratch_pos};
                        cargs[0] = Slot::make_ptr(Space::Frame, frame_idx, true, scratch_pos, 0, 16, 4);
                        emit(cur_img, method, &ins, callee_img, callee.fn.method, "enter");
                        try {
                            (void)exec_frame(callee, std::move(cargs), c.stride);
                        } catch (...) {
                            emit(cur_img, method, &ins, callee_img, callee.fn.method, "unwind");
                            throw;
                        }
                        emit(cur_img, method, &ins, callee_img, callee.fn.method, "return");
                        push(frame.locals[scratch_pos]);
                        break;
                    }
                    const uint32_t arity = static_cast<uint32_t>(callee.args.size());
                    std::vector<Slot> cargs(arity);
                    for (uint32_t i = arity; i > 0; --i) cargs[i - 1] = pop();
                    emit(cur_img, method, &ins, callee_img, callee.fn.method, "enter");
                    Slot out;
                    try {
                        out = exec_frame(callee, std::move(cargs), c.stride);
                    } catch (...) {
                        emit(cur_img, method, &ins, callee_img, callee.fn.method, "unwind");
                        throw;
                    }
                    emit(cur_img, method, &ins, callee_img, callee.fn.method, "return");
                    if (callee.result.kind != VKind::Void) push(out);
                    break;
                }
                default:
                    throw metadata::ParseError{5, 0, "unexpected opcode in BigInteger execution"};
                }
            } catch (const ManagedThrow& thrown) {
                // Search enclosing Catch / Finally clauses in this frame
                bool handled = false;
                for (const auto& h : body.handlers) {
                    if (pc >= h.try_begin && pc < h.try_end) {
                        frame.sp = 0;
                        if (h.kind == 0) {
                            const uint32_t eid = static_cast<uint32_t>(exceptions.size());
                            exceptions.push_back({thrown.reason, thrown.message, thrown.parameter, thrown.hresult,
                                                  thrown.has_actual_i32, thrown.actual_i32});
                            Slot ex; ex.kind = VKind::Exception; ex.u64 = eid;
                            push(ex);
                            next_pc = h.handler_begin;
                            jumped = true;
                            handled = true;
                            break;
                        }
                        if (h.kind == 2) {
                            frame.eh_stack.push_back({true, 0, h.handler_end, thrown});
                            next_pc = h.handler_begin;
                            jumped = true;
                            handled = true;
                            break;
                        }
                    }
                }
                if (!handled) throw;
            }
            pc = jumped ? next_pc : pc + 1;
        }
    }
};

}  // namespace linked_bigint
}  // namespace

bool BigIntegerRequest::supported_member(uint32_t member_id) noexcept {
    return linked_bigint::supported_member_id(member_id);
}

bool BigIntegerRequest::parse(const Module& module, uint32_t token, uint32_t constraint, BigIntegerRequest& out) {
    out = {};
    Call call{};
    if (constraint) {
        if (!big_integer::constrained(module, token, constraint, call)) return false;
        if (!supported_member(call.id)) return false;
        out.member_id = call.id;
        out.constrained = true;
        out.signature = call.signature;
        return true;
    }
    if ((token >> 24) != 10) return false;
    const auto& t = module.tables;
    const uint32_t rid = token & mask;
    if (!rid || rid > t.count(10)) return false;
    const uint32_t parent = t.get(10, rid, 0);
    const auto name = t.string(t.get(10, rid, 1));
    const Shape shape(module, t.blob(t.get(10, rid, 2)));
    if (!big_integer::bind({module, token, 0, parent, name, shape, false, false}, call)) return false;
    if (!supported_member(call.id)) return false;
    out.member_id = call.id;
    out.constrained = false;
    out.signature = call.signature;
    return true;
}

std::shared_ptr<const LinkedBigInteger::Program> LinkedBigInteger::bind_program(
        const Module& numerics, const Module& core) {
    auto prog = std::make_shared<Program>(numerics, core);
    linked_bigint::Binder binder(*prog);
    binder.bind_all();
    return prog;
}

LinkedBigInteger::LinkedBigInteger(std::shared_ptr<const Program> program, uint32_t member_id,
                                   bool constrained, const Signature& signature)
    : program_(std::move(program)), member_id_(member_id), constrained_(constrained), signature_(signature) {
    const auto it = program_->member_roots.find(member_id_);
    require(it != program_->member_roots.end(), "missing bound BigInteger root method");
    entry_ = it->second;
}

const Image& LinkedBigInteger::image() const { return program_->numerics.image; }
const Method& LinkedBigInteger::target() const { return *program_->bodies.at({false, entry_}).fn.method; }
size_t LinkedBigInteger::bytes() const { return program_->member_bytes.at(member_id_); }

bool LinkedBigInteger::matches(const Call& call, uint32_t token) const {
    return call.builtin == Builtin::LinkedBigInteger && call.method == token &&
           call.id == member_id_ && !call.specialization &&
           call.signature.instance == signature_.instance &&
           call.signature.result == signature_.result &&
           call.signature.parameters == signature_.parameters;
}

LinkedBigInteger::Result LinkedBigInteger::execute(
        ArrayStatics& statics, Storage& storage, Bytes& bytes, FrameBlocks& blocks,
        uint32_t& min_int_bits_ref, const BigVal* receiver,
        const std::vector<Input>& inputs, const interp::Options& options, Trace* trace) const {
    linked_bigint::Runner runner{*program_, statics, storage, bytes, blocks, min_int_bits_ref, options, trace};
    if (trace) trace->clear();
    const auto& root = program_->bodies.at({false, entry_});
    const auto& spec = big_integer::members[member_id_];
    runner.result.execution.image = &program_->numerics.image;
    runner.result.execution.method = root.fn.method;
    try {
        // Reserve a root pseudo-frame slot if we have a `this` receiver (for instance methods & ctors).
        std::vector<linked_bigint::Slot> args;
        const bool is_ctor = spec.op == big_integer::Op::Construct;
        if (spec.instance) {
            // Create frame 0 as a tiny carrier for `this` receiver slot so `this` is a checked Frame Ptr!
            runner.frames.emplace_back();
            auto& carrier = runner.frames.back();
            carrier.locals.push_back(linked_bigint::Slot::make_big(receiver ? *receiver : BigVal{}));
            args.push_back(linked_bigint::Slot::make_ptr(linked_bigint::Space::Frame, 0, true, 0, 0, 16, 4));
        }
        for (size_t i = 0; i < inputs.size(); ++i) {
            const auto& in = inputs[i];
            const char code = spec.args[i];
            if (code == '&') {
                args.push_back(linked_bigint::Slot::make_ptr(linked_bigint::Space::OutBigInt, 0, false, 0, 0, 16, 4));
                continue;
            }
            if (code == '!') {
                args.push_back(linked_bigint::Slot::make_ptr(linked_bigint::Space::OutI32, 0, false, 0, 0, 4, 4));
                continue;
            }
            switch (in.tag) {
            case Input::Tag::I32:
                args.push_back(linked_bigint::Slot::make_i32(static_cast<uint32_t>(in.u64)));
                break;
            case Input::Tag::I64:
                args.push_back(code == 'n' || code == 'U' ? linked_bigint::Slot::make_native(in.u64)
                                                          : linked_bigint::Slot::make_i64(in.u64));
                break;
            case Input::Tag::Big:
                args.push_back(linked_bigint::Slot::make_big(in.big));
                break;
            case Input::Tag::ByteArray:
                args.push_back(linked_bigint::Slot::make_byte_arr(in.id));
                break;
            case Input::Tag::ByteSpan: {
                const auto sp = in.stack_backed ? linked_bigint::Space::StackBytes
                              : in.id ? linked_bigint::Space::ByteArray : linked_bigint::Space::None;
                args.push_back(linked_bigint::Slot::make_span(sp, in.id, in.index, in.count, 1));
                break;
            }
            case Input::Tag::BoxedBig: {
                linked_bigint::Slot b;
                b.kind = linked_bigint::VKind::BoxedBig;
                b.big = in.big;
                args.push_back(b);
                break;
            }
            case Input::Tag::NullObject: {
                linked_bigint::Slot n;
                n.kind = linked_bigint::VKind::ObjectRef;
                n.u64 = 0;
                args.push_back(n);
                break;
            }
            case Input::Tag::OtherObject: {
                linked_bigint::Slot o;
                o.kind = linked_bigint::VKind::ObjectRef;
                o.u64 = 1;
                args.push_back(o);
                break;
            }
            }
        }
        const auto out = runner.exec_frame(root, std::move(args), 0);
        if (is_ctor) {
            runner.result.big = runner.frames.front().locals.front().big;
        } else if (spec.result == 'B') {
            require(out.kind == linked_bigint::VKind::BigInt, "expected BigInteger return");
            runner.result.big = out.big;
        } else if (spec.result == 'P') {
            require(out.kind == linked_bigint::VKind::TupleBig, "expected ValueTuple<BigInteger,BigInteger> return");
            runner.result.big = out.big;
            runner.result.out_big = out.big2;
            runner.result.has_out_big = true;
        } else if (spec.result == 'a') {
            require(out.kind == linked_bigint::VKind::ByteArray, "expected byte[] return");
            runner.result.byte_array = static_cast<uint32_t>(out.u64);
        } else if (spec.result != 'v') {
            runner.result.scalar = out.u64;
        }
        runner.result.execution.method = nullptr;
        runner.result.execution.il_offset = 0;
    } catch (const linked_bigint::ManagedThrow& thrown) {
        runner.result.execution.image = thrown.image ? thrown.image : &program_->numerics.image;
        runner.result.execution.method = thrown.method;
        runner.result.execution.il_offset = thrown.il;
        runner.result.execution.status = 6;
        runner.result.execution.reason = thrown.reason;
        runner.result.message = thrown.message;
        runner.result.parameter = thrown.parameter;
        runner.result.hresult = thrown.hresult;
        runner.result.has_actual_i32 = thrown.has_actual_i32;
        runner.result.actual_i32 = thrown.actual_i32;
    } catch (const metadata::ParseError& error) {
        runner.result.execution.status = error.status;
        runner.result.execution.reason = error.reason;
    }
    if (spec.instance && !runner.frames.empty()) runner.frames.pop_front();
    return runner.result;
}
