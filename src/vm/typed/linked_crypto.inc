#include "vm/typed/linked_crypto.h"

#include "metadata/assembly_refs.h"
#include "metadata/generic_constraints.h"
#include "metadata/type_spec.h"
#include "metadata/user_string.h"
#include "vm/typed/linked_format.h"
#include "vm/typed/linked_resource.h"
#include "vm/typed/linked_signature.h"
#include "vm/typed/strings.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifdef ZeroMemory
#undef ZeroMemory
#endif
#endif

#include <algorithm>
#include <array>
#include <cstring>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace novaclr::vm::typed {

namespace crypto_il {

constexpr uint32_t mask = 0xffffffu;
constexpr size_t max_stack = 8;
constexpr size_t max_locals = 6;
constexpr size_t max_args = 4;
constexpr uint32_t max_random_bytes = 64u << 20;

constexpr std::string_view crypto_asm_id =
    "System.Security.Cryptography, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
constexpr std::string_view runtime_asm_id =
    "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";

static void require(bool ok, const char* reason) {
    if (!ok) throw metadata::ParseError{5, 0, reason};
}

static int32_t os_bcrypt_gen_random(uint8_t* buffer, uint32_t count, uint32_t flags) {
#ifdef _WIN32
    using Fn = int32_t(__stdcall*)(void*, uint8_t*, uint32_t, uint32_t);
    static const Fn fn = []() -> Fn {
        const HMODULE mod = LoadLibraryExW(L"bcrypt.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!mod) return nullptr;
        return reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(mod, "BCryptGenRandom")));
    }();
    if (!fn) return static_cast<int32_t>(0xc0000135u);
    return fn(nullptr, buffer, count, flags);
#else
    (void)buffer;
    (void)count;
    (void)flags;
    return static_cast<int32_t>(0xc0000002u);
#endif
}

enum class K : uint8_t {
    Void,
    I32,
    I64,
    Native,
    Text,
    BoxInt,
    TypeHandle,
    TypeObj,
    ByteRef,
    PinnedRef,
    BytePtr,
    U32Ref,
    RoSpan,
    RoSpanRef,
    Span,
    SpanRef,
    U32Span,
    U32SpanRef,
    IntPtrRef,
    Block16,
    Block16Ref,
    Block64,
    Block64Ref,
    Exception,
};

enum class Id : uint8_t {
    // Managed bodies in System.Security.Cryptography.dll
    CryptoFixedTimeEquals,
    CryptoZeroMemory,
    CryptoFill,
    CryptoGetInt32One,
    CryptoGetInt32Two,
    CryptoFillSpan,
    CryptoGetBytes,
    CryptoSrInvalidRange,
    // Managed bodies in System.Private.CoreLib.dll
    CoreRoSpanLength,
    CoreRoSpanItem,
    CoreSpanClear,
    CoreClearWithoutRefs,
    CoreBufferZeroMemory,
    CoreSpanByteLength,
    CoreSpanU32Length,
    CoreSpanPinnableRef,
    CoreSpanCtorOne,
    CoreSpanCtorTwo,
    CoreMemoryMarshalAsBytes,
    CoreMemoryMarshalGetRef,
    CoreThrowIfNegativeOrZero,
    CoreInt32IsNegative,
    CoreInt32IsZero,
    CoreThrowNegativeOrZero,
    CoreSrMustBeNonNegativeNonZero,
    ManagedCount,
    // Service / P/Invoke / QCall / intrinsic boundaries (audited as "service")
    CryptoBCryptGenRandom,
    CryptoCreateCryptoEx,
    CryptoSrGetResourceString,
    CoreThrowIndexOutOfRange,
    CoreUnsafeAddNInt,
    CoreUnsafeAddNUInt,
    CoreUnsafeAddInt,
    CoreIsRefOrContainsRef,
    CoreUnsafeAsIntPtr,
    CoreUnsafeAsByte,
    CoreUnsafeAsU32ToByte,
    CoreClearWithRefs,
    CoreUnsafeWriteUnaligned,
    CoreUnsafeOpportunisticMisalignment,
    CoreUnsafeReadUnalignedByte,
    CoreBufferZeroQCall,
    CoreUnsafeNullRef,
    CoreTypeFromHandle,
    CoreThrowInvalidTypeWithPointers,
    CoreSrGetResourceString,
    CoreSrFormatTwo,
    CoreArgExCtor,
    CoreArgOutOfRangeCtor3,
    Count,
};

enum class FieldKind : uint8_t {
    None,
    RoSpanRef,
    RoSpanLen,
    SpanRef,
    SpanLen,
    IntPtrZero,
};

struct Step {
    Id target = Id::Count;
    FieldKind field = FieldKind::None;
    uint8_t width = 0;        // element width for WriteUnaligned / sizeof / initobj
    std::u16string literal;   // ldstr payload
};

struct Body {
    Function function;
    const Module* module = nullptr;
    const Method* method = nullptr;
    K result = K::Void;
    std::vector<K> parameters;
    std::vector<K> locals;
    std::vector<Step> steps;
    uint32_t element_size = 0; // closed sizeof(T) for Span<byte>/AsBytes<uint>
    bool is_ctor = false;
    K ctor_result = K::Void;
};

enum class Domain : uint8_t { None, View0, View1, LocalU32, NullRef };

struct Cell {
    K kind = K::Void;
    Domain domain = Domain::None;
    uint64_t val = 0;
    uint32_t len = 0;
    uint32_t msg = 0;
    uint32_t actual = 0;
    bool writable = false;
    bool has_actual = false;
    uint32_t* local_u32 = nullptr;
};

using Args = std::array<Cell, max_args>;

struct Context {
    const LinkedCrypto::View* views;
    StringPool& strings;
    uint64_t& budget;
    const LinkedCrypto::Trace& trace;
    const LinkedCrypto::Resource& resource;
};

struct Stack {
    std::array<Cell, max_stack> cells{};
    size_t size = 0;
    uint32_t initialized = 0;
    bool pinned_live = false;

    Cell pop(K expected) {
        require(size && cells[size - 1].kind == expected, "invalid crypto operand");
        return cells[--size];
    }

    void push(Cell value, size_t limit) {
        require(size < limit && value.kind != K::Void, "crypto stack limit");
        cells[size++] = value;
    }
};

static const LinkedCrypto::View& view_of(const Context& ctx, Domain d) {
    if (d == Domain::View0) return ctx.views[0];
    if (d == Domain::View1) return ctx.views[1];
    throw StorageError{3, "invalid crypto span domain"};
}

static uint32_t domain_limit(const Context& ctx, const Cell& ref) {
    if (ref.domain == Domain::View0) return ctx.views[0].count;
    if (ref.domain == Domain::View1) return ctx.views[1].count;
    if (ref.domain == Domain::LocalU32) return 4u;
    return 0u;
}

static uint8_t read_byte(const Context& ctx, const Cell& ref, uint64_t extra, const Method& m, uint32_t il,
                         const Image* img) {
    const uint32_t limit = domain_limit(ctx, ref);
    if (ref.domain == Domain::None || ref.domain == Domain::NullRef ||
        ref.val > limit || extra >= limit - ref.val)
        throw ir::Error{3, m.token, il, "crypto byte read out of bounds", img};
    const uint32_t pos = static_cast<uint32_t>(ref.val + extra);
    if (ref.domain == Domain::LocalU32) {
        if (!ref.local_u32) throw ir::Error{3, m.token, il, "null crypto local slot", img};
        return static_cast<uint8_t>((*ref.local_u32 >> (pos * 8u)) & 0xffu);
    }
    const auto& view = view_of(ctx, ref.domain);
    if (!view.read) throw ir::Error{3, m.token, il, "missing crypto span reader", img};
    return view.read(pos);
}

static void write_byte(const Context& ctx, const Cell& ref, uint64_t extra, uint8_t byte, const Method& m,
                       uint32_t il, const Image* img) {
    const uint32_t limit = domain_limit(ctx, ref);
    if (!ref.writable || ref.domain == Domain::None || ref.domain == Domain::NullRef ||
        ref.val > limit || extra >= limit - ref.val)
        throw ir::Error{3, m.token, il, "crypto byte write out of bounds", img};
    const uint32_t pos = static_cast<uint32_t>(ref.val + extra);
    if (ref.domain == Domain::LocalU32) {
        if (!ref.local_u32) throw ir::Error{3, m.token, il, "null crypto local slot", img};
        const uint32_t shift = pos * 8u;
        *ref.local_u32 = (*ref.local_u32 & ~(0xffu << shift)) | (static_cast<uint32_t>(byte) << shift);
        return;
    }
    const auto& view = view_of(ctx, ref.domain);
    if (!view.writable || !view.write) throw ir::Error{3, m.token, il, "readonly crypto span write", img};
    view.write(pos, byte);
}

static uint32_t find_type(const Module& mod, std::string_view ns, std::string_view name,
                          uint32_t enclosing = 0) {
    uint32_t found = 0;
    const auto& t = mod.tables;
    for (const auto& entry : mod.classes) {
        if (entry.second.enclosing != enclosing) continue;
        const auto row = entry.first & mask;
        if (t.string(t.get(2, row, 2)) == ns && t.string(t.get(2, row, 1)) == name) {
            require(!found, "ambiguous crypto TypeDef");
            found = entry.first;
        }
    }
    require(found != 0, "missing crypto TypeDef");
    return found;
}

static bool blob_eq(const Module& mod, uint32_t table, uint32_t row, uint32_t col,
                    const std::vector<uint8_t>& bytes) {
    const auto range = mod.tables.blob(mod.tables.get(table, row, col));
    return range.size == bytes.size() &&
           std::equal(bytes.begin(), bytes.end(), mod.image.bytes.data() + range.offset);
}

static bool blob_eq_raw(const Module& mod, size_t offset, size_t size,
                        std::initializer_list<uint8_t> bytes) {
    return size == bytes.size() &&
           std::equal(bytes.begin(), bytes.end(), mod.image.bytes.data() + offset);
}

static void encode_coded(std::vector<uint8_t>& out, uint32_t coded) {
    if (coded < 0x80u) {
        out.push_back(static_cast<uint8_t>(coded));
    } else if (coded < 0x4000u) {
        out.push_back(static_cast<uint8_t>(0x80u | (coded >> 8)));
        out.push_back(static_cast<uint8_t>(coded & 0xffu));
    } else {
        out.push_back(static_cast<uint8_t>(0xc0u | (coded >> 24)));
        out.push_back(static_cast<uint8_t>((coded >> 16) & 0xffu));
        out.push_back(static_cast<uint8_t>((coded >> 8) & 0xffu));
        out.push_back(static_cast<uint8_t>(coded & 0xffu));
    }
}

static bool is_runtime_or_core_typeref(const Module& mod, uint32_t tr_token,
                                       std::string_view ns, std::string_view name) {
    if ((tr_token >> 24) != 1) return false;
    const auto row = tr_token & mask;
    const auto& t = mod.tables;
    if (!row || row > t.count(1)) return false;
    if (t.string(t.get(1, row, 2)) != ns || t.string(t.get(1, row, 1)) != name) return false;
    const auto scope = t.get(1, row, 0);
    if ((scope & 3u) != 2u) return false;  // ResolutionScope::AssemblyRef
    const auto asm_rid = scope >> 2;
    if (!asm_rid || asm_rid > t.count(35)) return false;
    const auto id = metadata::read_assembly_ref(mod.pe, t, asm_rid);
    return id == runtime_asm_id || id == core_identity;
}

static const Method& find_method_by_sig(const Module& mod, uint32_t owner_td, std::string_view name,
                                        uint16_t flags, uint16_t impl, const std::vector<uint8_t>& sig) {
    const Method* selected = nullptr;
    const auto& t = mod.tables;
    for (const auto& m : mod.image.methods) {
        if (m.name != name) continue;
        const auto owner_it = mod.owners.find(m.token);
        if (owner_it == mod.owners.end() || owner_it->second != owner_td) continue;
        const auto row = m.token & mask;
        if (!blob_eq(mod, 6, row, 4, sig)) continue;
        const auto raw_sig = t.blob(t.get(6, row, 4));
        require(!selected && (m.token >> 24) == 6 && m.flags == flags && m.impl_flags == impl &&
                t.get(6, row, 2) == flags && t.get(6, row, 1) == impl && t.get(6, row, 0) == m.rva &&
                t.string(t.get(6, row, 3)) == name && raw_sig.offset == m.signature_offset &&
                raw_sig.size == m.signature_size,
                "invalid or duplicate crypto MethodDef");
        selected = &m;
    }
    require(selected != nullptr, "missing crypto MethodDef");
    return *selected;
}

static void verify_impl_map(const Module& mod, const Method& m, uint16_t expected_attr,
                            std::string_view expected_import, std::string_view expected_dll) {
    require(!m.rva && !m.il_size, "P/Invoke method must not have IL body");
    const auto& t = mod.tables;
    const uint32_t coded = ((m.token & mask) << 1) | 1u;  // MemberForwarded::MethodDef
    unsigned matches = 0;
    for (uint32_t row = 1; row <= t.count(28); ++row) {
        if (t.get(28, row, 1) != coded) continue;
        const auto mod_ref = t.get(28, row, 3);
        require(t.get(28, row, 0) == expected_attr &&
                t.string(t.get(28, row, 2)) == expected_import &&
                mod_ref && mod_ref <= t.count(26) &&
                t.string(t.get(26, mod_ref, 0)) == expected_dll,
                "invalid crypto P/Invoke ImplMap");
        ++matches;
    }
    require(matches == 1, "missing or duplicate crypto P/Invoke ImplMap");
}

static uint8_t verify_block_type(const Module& core, uint32_t td_token, uint32_t span_helpers_td,
                                 uint32_t value_type_td) {
    require((td_token >> 24) == 2, "expected Block TypeDef");
    const auto row = td_token & mask;
    const auto& t = core.tables;
    const auto cls_it = core.classes.find(td_token);
    require(cls_it != core.classes.end(), "missing Block class");
    const auto& cls = cls_it->second;
    const auto name = t.string(t.get(2, row, 1));
    require(!cls.generic && !cls.initializer && cls.enclosing == span_helpers_td &&
            cls.base == value_type_td && t.string(t.get(2, row, 2)).empty() &&
            (name == "Block16" || name == "Block64"),
            "invalid SpanHelpers Block type");
    const uint8_t expected_size = name == "Block16" ? 16u : 64u;
    unsigned found = 0;
    for (uint32_t i = 1; i <= t.count(15); ++i) {
        if (t.get(15, i, 2) != row) continue;
        require(t.get(15, i, 0) == 0 && t.get(15, i, 1) == expected_size, "invalid Block ClassLayout");
        ++found;
    }
    require(found == 1, "missing Block ClassLayout");
    return expected_size;
}

class Program {
public:
    const Module& crypto;
    const Module& core;
    LinkedCrypto::Entry entry = LinkedCrypto::Entry::FixedTimeEquals;
    Id root = Id::Count;
    size_t total_bytes = 0;
    std::array<Body, static_cast<size_t>(Id::Count)> bodies{};

    // CoreLib key TypeDefs
    uint32_t core_value_type = 0;
    uint32_t core_span = 0;
    uint32_t core_ro_span = 0;
    uint32_t core_span_helpers = 0;
    uint32_t core_block16 = 0;
    uint32_t core_block64 = 0;
    uint32_t core_buffer = 0;
    uint32_t core_unsafe = 0;
    uint32_t core_runtime_helpers = 0;
    uint32_t core_memory_marshal = 0;
    uint32_t core_throw_helper = 0;
    uint32_t core_type = 0;
    uint32_t core_arg_ex = 0;
    uint32_t core_arg_oor_ex = 0;
    uint32_t core_int32 = 0;
    uint32_t core_inumber_base = 0;
    uint32_t core_sr = 0;

    // Crypto key TypeDefs
    uint32_t crypto_ops = 0;
    uint32_t crypto_rng = 0;
    uint32_t crypto_rng_impl = 0;
    uint32_t crypto_interop = 0;
    uint32_t crypto_bcrypt = 0;
    uint32_t crypto_ntstatus = 0;
    uint32_t crypto_sr = 0;

    Program(const Module& crypto_mod, const Module& core_mod, uint32_t declaration)
        : crypto(crypto_mod), core(core_mod) {
        require(metadata::token_identity(crypto.pe, crypto.tables) == crypto_asm_id,
                "crypto graph requires System.Security.Cryptography");
        require(linked_core_module(core), "crypto graph requires System.Private.CoreLib");

        // Resolve CoreLib types
        core_value_type = find_type(core, "System", "ValueType");
        core_span = find_type(core, "System", "Span`1");
        core_ro_span = find_type(core, "System", "ReadOnlySpan`1");
        core_span_helpers = find_type(core, "System", "SpanHelpers");
        core_block16 = find_type(core, "", "Block16", core_span_helpers);
        core_block64 = find_type(core, "", "Block64", core_span_helpers);
        require(verify_block_type(core, core_block16, core_span_helpers, core_value_type) == 16u, "Block16");
        require(verify_block_type(core, core_block64, core_span_helpers, core_value_type) == 64u, "Block64");
        core_buffer = find_type(core, "System", "Buffer");
        core_unsafe = find_type(core, "System.Runtime.CompilerServices", "Unsafe");
        core_runtime_helpers = find_type(core, "System.Runtime.CompilerServices", "RuntimeHelpers");
        core_memory_marshal = find_type(core, "System.Runtime.InteropServices", "MemoryMarshal");
        core_throw_helper = find_type(core, "System", "ThrowHelper");
        core_type = find_type(core, "System", "Type");
        core_arg_ex = find_type(core, "System", "ArgumentException");
        core_arg_oor_ex = find_type(core, "System", "ArgumentOutOfRangeException");
        core_int32 = find_type(core, "System", "Int32");
        core_inumber_base = find_type(core, "System.Numerics", "INumberBase`1");
        core_sr = find_type(core, "System", "SR");

        // Resolve Crypto types
        crypto_ops = find_type(crypto, "System.Security.Cryptography", "CryptographicOperations");
        crypto_rng = find_type(crypto, "System.Security.Cryptography", "RandomNumberGenerator");
        crypto_rng_impl = find_type(crypto, "System.Security.Cryptography", "RandomNumberGeneratorImplementation");
        crypto_interop = find_type(crypto, "", "Interop");
        crypto_bcrypt = find_type(crypto, "", "BCrypt", crypto_interop);
        crypto_ntstatus = find_type(crypto, "", "NTSTATUS", crypto_bcrypt);
        crypto_sr = find_type(crypto, "System", "SR");

        // Identify the entry MethodDef in crypto
        const Method* root_method = nullptr;
        for (const auto& m : crypto.image.methods) {
            if (m.token == declaration) {
                root_method = &m;
                break;
            }
        }
        require(root_method != nullptr && (declaration >> 24) == 6, "crypto declaration not found");
        const auto owner_it = crypto.owners.find(declaration);
        require(owner_it != crypto.owners.end(), "crypto declaration owner missing");
        const uint32_t owner_td = owner_it->second;

        if (owner_td == crypto_ops && root_method->name == "FixedTimeEquals") {
            entry = LinkedCrypto::Entry::FixedTimeEquals;
            root = Id::CryptoFixedTimeEquals;
            bind_fixed_time_equals(*root_method);
        } else if (owner_td == crypto_ops && root_method->name == "ZeroMemory") {
            entry = LinkedCrypto::Entry::ZeroMemory;
            root = Id::CryptoZeroMemory;
            bind_zero_memory(*root_method);
        } else if (owner_td == crypto_rng && root_method->name == "Fill") {
            entry = LinkedCrypto::Entry::Fill;
            root = Id::CryptoFill;
            bind_fill(*root_method);
        } else if (owner_td == crypto_rng && root_method->name == "GetInt32" && root_method->parameter_count == 1) {
            entry = LinkedCrypto::Entry::GetInt32One;
            root = Id::CryptoGetInt32One;
            bind_get_int32_one(*root_method);
        } else if (owner_td == crypto_rng && root_method->name == "GetInt32" && root_method->parameter_count == 2) {
            entry = LinkedCrypto::Entry::GetInt32Two;
            root = Id::CryptoGetInt32Two;
            bind_get_int32_two(*root_method);
        } else {
            require(false, "unsupported crypto entry method");
        }

        // Static abstract verification of every decoded body
        for (size_t i = 0; i < static_cast<size_t>(Id::ManagedCount); ++i) {
            const auto id = static_cast<Id>(i);
            if (!bodies[i].method) continue;
            Args dummy{};
            evaluate(id, dummy, nullptr, 0);
        }
    }

    const Body& at(Id id) const { return bodies[static_cast<size_t>(id)]; }
    Body& at(Id id) { return bodies[static_cast<size_t>(id)]; }

    Signature entry_signature() const {
        switch (entry) {
        case LinkedCrypto::Entry::FixedTimeEquals:
            return {{Kind::I32}, {{Kind::ReadOnlyByteSpan}, {Kind::ReadOnlyByteSpan}}, false};
        case LinkedCrypto::Entry::ZeroMemory:
        case LinkedCrypto::Entry::Fill:
            return {{}, {{Kind::ByteSpan}}, false};
        case LinkedCrypto::Entry::GetInt32One:
            return {{Kind::I32}, {{Kind::I32}}, false};
        case LinkedCrypto::Entry::GetInt32Two:
            return {{Kind::I32}, {{Kind::I32}, {Kind::I32}}, false};
        }
        return {};
    }

    Cell evaluate(Id id, Args args, Context* ctx, uint32_t depth) const;

private:
    using E = metadata::ElementType;

    void register_service(Id id, const Module& mod, const Method& m, K res, std::vector<K> params) {
        auto& b = at(id);
        if (b.method) {
            require(b.method == &m && b.module == &mod, "conflicting crypto service binding");
            return;
        }
        b.module = &mod;
        b.method = &m;
        b.result = res;
        b.parameters = std::move(params);
    }

    void decode_body(Id id, const Module& mod, const Method& m, K res, std::vector<K> params,
                     std::vector<K> locals, uint32_t element_size = 0, bool is_ctor = false,
                     K ctor_res = K::Void) {
        auto& b = at(id);
        if (b.method) {
            require(b.method == &m && b.module == &mod, "conflicting crypto body binding");
            return;
        }
        const auto& t = mod.tables;
        const auto header = mod.pe.method_body(m.rva, t.offset(6, m.token & mask, 0),
                                               {t.count(1), t.count(2), t.count(27)});
        require(m.rva && m.il_size && m.il_size <= 512 && !m.has_sections && !header.has_sections &&
                header.il.offset == m.il_offset && header.il.size == m.il_size &&
                header.local_signature == m.local_signature && header.max_stack == m.max_stack &&
                m.max_stack <= max_stack && m.local_count == locals.size() &&
                locals.size() <= max_locals && params.size() <= max_args &&
                (locals.empty() ? !m.local_signature : (m.local_signature >> 24) == 17),
                "invalid crypto method body header");
        b.module = &mod;
        b.method = &m;
        b.result = res;
        b.parameters = std::move(params);
        b.locals = std::move(locals);
        b.element_size = element_size;
        b.is_ctor = is_ctor;
        b.ctor_result = ctor_res;
        b.function.origin = &mod.image;
        b.function.owner = mod.owners.at(m.token);
        b.function.method = &m;
        decode(mod, b.function);
        b.steps.resize(b.function.code.size());
        total_bytes += m.il_size;
    }

    void verify_locals(const Module& mod, const Method& m,
                       const std::function<bool(const std::vector<metadata::TypeNode>&)>& check_fn) const {
        const auto& t = mod.tables;
        const auto sig = t.blob(t.get(17, m.local_signature & mask, 0));
        const auto scope = metadata::method_definition_scope(t, m.token);
        const auto nodes = metadata::decode_local_signature_tree(
            mod.image.bytes.data() + sig.offset, sig.size, sig.offset,
            {t.count(2), t.count(1), scope.type_arity, scope.method_arity});
        require(nodes.size() == m.local_count && check_fn(nodes), "unexpected crypto local signature");
    }

    static bool is_span_node(const Module& mod, const metadata::TypeNode& node, std::string_view span_name,
                             E elem_kind, bool in_core, uint32_t core_td) {
        if (node.kind != E::GenericInst || node.children.size() != 2) return false;
        const auto& head = node.children[0];
        const auto& arg = node.children[1];
        if (head.kind != E::ValueType || arg.kind != elem_kind) return false;
        if (in_core) return head.type_token == core_td;
        return is_runtime_or_core_typeref(mod, head.type_token, "System", span_name);
    }

    static const metadata::TypeNode& unwrap_mod(const metadata::TypeNode& node) {
        const auto* cur = &node;
        while ((cur->kind == E::RequiredModifier || cur->kind == E::OptionalModifier) &&
               cur->children.size() == 1) {
            cur = &cur->children[0];
        }
        return *cur;
    }

    static bool is_byref_of(const metadata::TypeNode& node, E inner) {
        const auto& u = unwrap_mod(node);
        return u.kind == E::ByRef && u.children.size() == 1 && u.children[0].kind == inner;
    }

    static bool is_pinned_byte_ref(const metadata::TypeNode& node) {
        return node.kind == E::Pinned && node.children.size() == 1 && is_byref_of(node.children[0], E::U1);
    }

    void verify_crypto_entry_sig(const Method& m, uint16_t flags, uint16_t impl,
                                 const std::function<bool(const metadata::MethodSignatureTree&)>& fn) const {
        const auto& t = crypto.tables;
        const auto row = m.token & mask;
        require(m.flags == flags && m.impl_flags == impl &&
                t.get(6, row, 2) == flags && t.get(6, row, 1) == impl && t.get(6, row, 0) == m.rva,
                "invalid crypto entry flags");
        metadata::MethodSignatureReader reader(crypto.pe, crypto.tables);
        const auto tree = reader.read(m.token);
        require(!tree.signature.calling_convention && !tree.generic_arity && fn(tree),
                "invalid crypto entry signature");
    }

    // Resolve MemberRef in `mod` whose parent is TypeSpec Span<T> or ReadOnlySpan<T>.
    bool match_span_member_ref(const Module& mod, uint32_t mr_token, std::string_view span_name,
                               E elem_kind, bool in_core, uint32_t core_td,
                               std::string_view member_name, std::initializer_list<uint8_t> sig_bytes) const {
        if ((mr_token >> 24) != 10) return false;
        const auto row = mr_token & mask;
        const auto& t = mod.tables;
        if (!row || row > t.count(10)) return false;
        if (t.string(t.get(10, row, 1)) != member_name) return false;
        const auto sig = t.blob(t.get(10, row, 2));
        if (!blob_eq_raw(mod, sig.offset, sig.size, sig_bytes)) return false;
        const auto parent = t.get(10, row, 0);
        if ((parent & 7u) != 4u) return false;  // MemberRefParent::TypeSpec
        const auto ts_rid = parent >> 3;
        if (!ts_rid || ts_rid > t.count(27)) return false;
        const auto ts_node = metadata::read_type_spec(mod.pe, t, 0x1b000000u | ts_rid, {1, 1}).type;
        return is_span_node(mod, ts_node, span_name, elem_kind, in_core, core_td);
    }

    // ---- Binding CoreLib building blocks ----

    void bind_core_ro_span_length() {
        const auto& m = find_method_by_sig(core, core_ro_span, "get_Length", 0x0886, 0x0000, {0x20, 0x00, 0x08});
        decode_body(Id::CoreRoSpanLength, core, m, K::I32, {K::RoSpanRef}, {});
        auto& b = at(Id::CoreRoSpanLength);
        for (size_t i = 0; i < b.function.code.size(); ++i) {
            const auto& ins = b.function.code[i];
            if (ins.op == 0x7b) {
                require(match_span_member_ref(core, ins.operand, "ReadOnlySpan`1", E::Var, true, core_ro_span,
                                              "_length", {0x06, 0x08}),
                        "unexpected ReadOnlySpan.get_Length field");
                b.steps[i].field = FieldKind::RoSpanLen;
            }
        }
    }

    void bind_core_ro_span_item() {
        // Signature: 20 01 1F <IsReadOnlyAttribute> 10 13 00 08
        const Method* found = nullptr;
        metadata::MethodSignatureReader reader(core.pe, core.tables);
        for (const auto& m : core.image.methods) {
            if (m.name != "get_Item") continue;
            const auto it = core.owners.find(m.token);
            if (it == core.owners.end() || it->second != core_ro_span) continue;
            const auto sig = reader.read(m.token);
            if (sig.signature.calling_convention == 0x20 && !sig.generic_arity &&
                sig.signature.children.size() == 2 &&
                is_byref_of(sig.signature.children[0], E::Var) &&
                sig.signature.children[1].kind == E::I4) {
                require(!found && m.flags == 0x0886 && m.impl_flags == 0x0100, "invalid ReadOnlySpan.get_Item");
                found = &m;
            }
        }
        require(found != nullptr, "missing ReadOnlySpan.get_Item");
        decode_body(Id::CoreRoSpanItem, core, *found, K::ByteRef, {K::RoSpanRef, K::I32}, {});
        auto& b = at(Id::CoreRoSpanItem);
        const auto& throw_m = find_method_by_sig(core, core_throw_helper, "ThrowIndexOutOfRangeException",
                                                 0x0093, 0x0000, {0x00, 0x00, 0x01});
        register_service(Id::CoreThrowIndexOutOfRange, core, throw_m, K::Void, {});
        const auto& add_m = find_method_by_sig(core, core_unsafe, "Add", 0x0096, 0x0100,
                                               {0x10, 0x01, 0x02, 0x10, 0x1e, 0x00, 0x10, 0x1e, 0x00, 0x18});
        register_service(Id::CoreUnsafeAddNInt, core, add_m, K::ByteRef, {K::ByteRef, K::Native});
        for (size_t i = 0; i < b.function.code.size(); ++i) {
            const auto& ins = b.function.code[i];
            if (ins.op == 0x7b) {
                if (match_span_member_ref(core, ins.operand, "ReadOnlySpan`1", E::Var, true, core_ro_span,
                                          "_length", {0x06, 0x08}))
                    b.steps[i].field = FieldKind::RoSpanLen;
                else if (match_span_member_ref(core, ins.operand, "ReadOnlySpan`1", E::Var, true, core_ro_span,
                                               "_reference", {0x06, 0x10, 0x13, 0x00}))
                    b.steps[i].field = FieldKind::RoSpanRef;
                else
                    require(false, "unexpected ReadOnlySpan.get_Item field");
            } else if (ins.op == 0x28) {
                if (ins.operand == throw_m.token) {
                    b.steps[i].target = Id::CoreThrowIndexOutOfRange;
                } else if ((ins.operand >> 24) == 43) {
                    const auto spec = metadata::read_method_spec(core.pe, core.tables, ins.operand, {1, 0});
                    require(spec.method_token == add_m.token && spec.arguments.size() == 1 &&
                            spec.arguments[0].kind == E::Var && spec.arguments[0].variable == 0,
                            "unexpected ReadOnlySpan.get_Item MethodSpec");
                    b.steps[i].target = Id::CoreUnsafeAddNInt;
                } else {
                    require(false, "unexpected ReadOnlySpan.get_Item call");
                }
            }
        }
    }

    void bind_core_buffer_zero_memory() {
        const auto& wrapper = find_method_by_sig(core, core_buffer, "ZeroMemoryInternal", 0x0093, 0x0008,
                                                 {0x00, 0x02, 0x01, 0x10, 0x05, 0x19});
        verify_locals(core, wrapper, [](const auto& nodes) {
            return nodes.size() == 1 && is_pinned_byte_ref(nodes[0]);
        });
        const auto& qcall = find_method_by_sig(core, core_buffer, "ZeroMemoryInternal", 0x2091, 0x0080,
                                               {0x00, 0x02, 0x01, 0x0f, 0x01, 0x19});
        verify_impl_map(core, qcall, 0x0101, "Buffer_Clear", "QCall");
        register_service(Id::CoreBufferZeroQCall, core, qcall, K::Void, {K::BytePtr, K::Native});

        decode_body(Id::CoreBufferZeroMemory, core, wrapper, K::Void, {K::ByteRef, K::Native}, {K::PinnedRef});
        auto& b = at(Id::CoreBufferZeroMemory);
        for (size_t i = 0; i < b.function.code.size(); ++i) {
            const auto& ins = b.function.code[i];
            if (ins.op == 0x28) {
                require(ins.operand == qcall.token, "unexpected Buffer.ZeroMemoryInternal call");
                b.steps[i].target = Id::CoreBufferZeroQCall;
            }
        }
    }

    void bind_core_clear_without_refs() {
        const auto& m = find_method_by_sig(core, core_span_helpers, "ClearWithoutReferences", 0x0096, 0x0000,
                                           {0x00, 0x02, 0x01, 0x10, 0x05, 0x19});
        verify_locals(core, m, [&](const auto& nodes) {
            return nodes.size() == 5 && is_byref_of(nodes[0], E::U1) && nodes[1].kind == E::NativeUInt &&
                   nodes[2].kind == E::ValueType && nodes[2].type_token == core_block16 &&
                   nodes[3].kind == E::NativeUInt && nodes[4].kind == E::ValueType &&
                   nodes[4].type_token == core_block64;
        });
        decode_body(Id::CoreClearWithoutRefs, core, m, K::Void, {K::ByteRef, K::Native},
                    {K::ByteRef, K::Native, K::Block16, K::Native, K::Block64});

        const auto& add_nuint = find_method_by_sig(core, core_unsafe, "Add", 0x0096, 0x0100,
                                                   {0x10, 0x01, 0x02, 0x10, 0x1e, 0x00, 0x10, 0x1e, 0x00, 0x19});
        const auto& add_int = find_method_by_sig(core, core_unsafe, "Add", 0x0096, 0x0100,
                                                 {0x10, 0x01, 0x02, 0x10, 0x1e, 0x00, 0x10, 0x1e, 0x00, 0x08});
        const auto& write_u = find_method_by_sig(core, core_unsafe, "WriteUnaligned", 0x0096, 0x0100,
                                                 {0x10, 0x01, 0x02, 0x01, 0x10, 0x05, 0x1e, 0x00});
        const auto& read_u = find_method_by_sig(core, core_unsafe, "ReadUnaligned", 0x0096, 0x0100,
                                                {0x10, 0x01, 0x01, 0x1e, 0x00, 0x10, 0x05});
        const auto& misalign = find_method_by_sig(core, core_unsafe, "OpportunisticMisalignment", 0x0093, 0x0100,
                                                  {0x10, 0x01, 0x02, 0x19, 0x10, 0x1e, 0x00, 0x19});

        register_service(Id::CoreUnsafeAddNUInt, core, add_nuint, K::ByteRef, {K::ByteRef, K::Native});
        register_service(Id::CoreUnsafeAddInt, core, add_int, K::ByteRef, {K::ByteRef, K::I32});
        register_service(Id::CoreUnsafeWriteUnaligned, core, write_u, K::Void, {});  // width-checked per call
        register_service(Id::CoreUnsafeReadUnalignedByte, core, read_u, K::I32, {K::ByteRef});
        register_service(Id::CoreUnsafeOpportunisticMisalignment, core, misalign, K::Native, {K::ByteRef, K::Native});
        bind_core_buffer_zero_memory();

        auto& b = at(Id::CoreClearWithoutRefs);
        const auto& zero_m = *at(Id::CoreBufferZeroMemory).method;
        for (size_t i = 0; i < b.function.code.size(); ++i) {
            const auto& ins = b.function.code[i];
            if (ins.op == 0xfe15u) {
                if (ins.operand == core_block16) b.steps[i].width = 16u;
                else if (ins.operand == core_block64) b.steps[i].width = 64u;
                else require(false, "unexpected ClearWithoutReferences initobj");
            } else if (ins.op == 0x28) {
                if (ins.operand == zero_m.token) {
                    b.steps[i].target = Id::CoreBufferZeroMemory;
                } else if ((ins.operand >> 24) == 43) {
                    const auto spec = metadata::read_method_spec(core.pe, core.tables, ins.operand, {0, 0});
                    require(spec.arguments.size() == 1, "unexpected ClearWithoutReferences MethodSpec arity");
                    const auto& arg = spec.arguments[0];
                    if (spec.method_token == add_nuint.token && arg.kind == E::U1) {
                        b.steps[i].target = Id::CoreUnsafeAddNUInt;
                    } else if (spec.method_token == add_int.token && arg.kind == E::U1) {
                        b.steps[i].target = Id::CoreUnsafeAddInt;
                    } else if (spec.method_token == misalign.token && arg.kind == E::U1) {
                        b.steps[i].target = Id::CoreUnsafeOpportunisticMisalignment;
                    } else if (spec.method_token == read_u.token && arg.kind == E::U1) {
                        b.steps[i].target = Id::CoreUnsafeReadUnalignedByte;
                    } else if (spec.method_token == write_u.token) {
                        b.steps[i].target = Id::CoreUnsafeWriteUnaligned;
                        if (arg.kind == E::I2) b.steps[i].width = 2u;
                        else if (arg.kind == E::I4) b.steps[i].width = 4u;
                        else if (arg.kind == E::I8) b.steps[i].width = 8u;
                        else if (arg.kind == E::ValueType && arg.type_token == core_block16) b.steps[i].width = 16u;
                        else if (arg.kind == E::ValueType && arg.type_token == core_block64) b.steps[i].width = 64u;
                        else require(false, "unsupported WriteUnaligned element in ClearWithoutReferences");
                    } else {
                        require(false, "unexpected ClearWithoutReferences MethodSpec");
                    }
                } else {
                    require(false, "unexpected ClearWithoutReferences call");
                }
            }
        }
    }

    void bind_core_span_clear() {
        const auto& m = find_method_by_sig(core, core_span, "Clear", 0x0086, 0x0100, {0x20, 0x00, 0x01});
        decode_body(Id::CoreSpanClear, core, m, K::Void, {K::SpanRef}, {}, 1u);

        const auto& is_ref = find_method_by_sig(core, core_runtime_helpers, "IsReferenceOrContainsReferences",
                                                0x0096, 0x0000, {0x10, 0x01, 0x00, 0x02});
        const auto& as_m = find_method_by_sig(core, core_unsafe, "As", 0x0096, 0x0100,
                                              {0x10, 0x02, 0x01, 0x10, 0x1e, 0x01, 0x10, 0x1e, 0x00});
        const auto& clear_with = find_method_by_sig(core, core_span_helpers, "ClearWithReferences", 0x0096, 0x0000,
                                                    {0x00, 0x02, 0x01, 0x10, 0x18, 0x19});
        require(clear_with.rva && clear_with.il_size, "invalid ClearWithReferences body");

        register_service(Id::CoreIsRefOrContainsRef, core, is_ref, K::I32, {});
        register_service(Id::CoreUnsafeAsIntPtr, core, as_m, K::IntPtrRef, {K::ByteRef});
        register_service(Id::CoreUnsafeAsByte, core, as_m, K::ByteRef, {K::ByteRef});
        register_service(Id::CoreClearWithRefs, core, clear_with, K::Void, {K::IntPtrRef, K::Native});
        bind_core_clear_without_refs();

        auto& b = at(Id::CoreSpanClear);
        const auto& clear_without = *at(Id::CoreClearWithoutRefs).method;
        for (size_t i = 0; i < b.function.code.size(); ++i) {
            const auto& ins = b.function.code[i];
            if (ins.op == 0x7b) {
                if (match_span_member_ref(core, ins.operand, "Span`1", E::Var, true, core_span,
                                          "_length", {0x06, 0x08}))
                    b.steps[i].field = FieldKind::SpanLen;
                else if (match_span_member_ref(core, ins.operand, "Span`1", E::Var, true, core_span,
                                               "_reference", {0x06, 0x10, 0x13, 0x00}))
                    b.steps[i].field = FieldKind::SpanRef;
                else
                    require(false, "unexpected Span.Clear field");
            } else if (ins.op == 0xfe1cu) {
                require((ins.operand >> 24) == 27 &&
                        blob_eq(core, 27, ins.operand & mask, 0, {0x13, 0x00}),
                        "unexpected Span.Clear sizeof operand");
                b.steps[i].width = 1u;
            } else if (ins.op == 0x28) {
                if (ins.operand == clear_with.token) {
                    b.steps[i].target = Id::CoreClearWithRefs;
                } else if (ins.operand == clear_without.token) {
                    b.steps[i].target = Id::CoreClearWithoutRefs;
                } else if ((ins.operand >> 24) == 43) {
                    const auto spec = metadata::read_method_spec(core.pe, core.tables, ins.operand, {1, 0});
                    if (spec.method_token == is_ref.token && spec.arguments.size() == 1 &&
                        spec.arguments[0].kind == E::Var && spec.arguments[0].variable == 0) {
                        b.steps[i].target = Id::CoreIsRefOrContainsRef;
                    } else if (spec.method_token == as_m.token && spec.arguments.size() == 2 &&
                               spec.arguments[0].kind == E::Var && spec.arguments[0].variable == 0 &&
                               spec.arguments[1].kind == E::NativeInt) {
                        b.steps[i].target = Id::CoreUnsafeAsIntPtr;
                    } else if (spec.method_token == as_m.token && spec.arguments.size() == 2 &&
                               spec.arguments[0].kind == E::Var && spec.arguments[0].variable == 0 &&
                               spec.arguments[1].kind == E::U1) {
                        b.steps[i].target = Id::CoreUnsafeAsByte;
                    } else {
                        require(false, "unexpected Span.Clear MethodSpec");
                    }
                } else {
                    require(false, "unexpected Span.Clear call");
                }
            }
        }
    }

    void bind_core_span_length(Id id, K self_kind) {
        const auto& m = find_method_by_sig(core, core_span, "get_Length", 0x0886, 0x0000, {0x20, 0x00, 0x08});
        decode_body(id, core, m, K::I32, {self_kind}, {});
        auto& b = at(id);
        for (size_t i = 0; i < b.function.code.size(); ++i) {
            const auto& ins = b.function.code[i];
            if (ins.op == 0x7b) {
                require(match_span_member_ref(core, ins.operand, "Span`1", E::Var, true, core_span,
                                              "_length", {0x06, 0x08}),
                        "unexpected Span.get_Length field");
                b.steps[i].field = FieldKind::SpanLen;
            }
        }
    }

    void bind_core_span_pinnable_ref() {
        const auto& m = find_method_by_sig(core, core_span, "GetPinnableReference", 0x0086, 0x0000,
                                           {0x20, 0x00, 0x10, 0x13, 0x00});
        verify_locals(core, m, [](const auto& nodes) {
            return nodes.size() == 1 && is_byref_of(nodes[0], E::Var);
        });
        decode_body(Id::CoreSpanPinnableRef, core, m, K::ByteRef, {K::SpanRef}, {K::ByteRef});

        const auto& null_ref = find_method_by_sig(core, core_unsafe, "NullRef", 0x0096, 0x0100,
                                                  {0x10, 0x01, 0x00, 0x10, 0x1e, 0x00});
        register_service(Id::CoreUnsafeNullRef, core, null_ref, K::ByteRef, {});

        auto& b = at(Id::CoreSpanPinnableRef);
        for (size_t i = 0; i < b.function.code.size(); ++i) {
            const auto& ins = b.function.code[i];
            if (ins.op == 0x7b) {
                if (match_span_member_ref(core, ins.operand, "Span`1", E::Var, true, core_span,
                                          "_length", {0x06, 0x08}))
                    b.steps[i].field = FieldKind::SpanLen;
                else if (match_span_member_ref(core, ins.operand, "Span`1", E::Var, true, core_span,
                                               "_reference", {0x06, 0x10, 0x13, 0x00}))
                    b.steps[i].field = FieldKind::SpanRef;
                else
                    require(false, "unexpected Span.GetPinnableReference field");
            } else if (ins.op == 0x28) {
                require((ins.operand >> 24) == 43, "unexpected Span.GetPinnableReference call");
                const auto spec = metadata::read_method_spec(core.pe, core.tables, ins.operand, {1, 0});
                require(spec.method_token == null_ref.token && spec.arguments.size() == 1 &&
                        spec.arguments[0].kind == E::Var && spec.arguments[0].variable == 0,
                        "unexpected Span.GetPinnableReference MethodSpec");
                b.steps[i].target = Id::CoreUnsafeNullRef;
            }
        }
    }

    void bind_core_span_ctor_one() {
        const auto& m = find_method_by_sig(core, core_span, ".ctor", 0x1886, 0x0100,
                                           {0x20, 0x01, 0x01, 0x10, 0x13, 0x00});
        decode_body(Id::CoreSpanCtorOne, core, m, K::Void, {K::U32SpanRef, K::U32Ref}, {}, 4u, true, K::U32Span);
        auto& b = at(Id::CoreSpanCtorOne);
        for (size_t i = 0; i < b.function.code.size(); ++i) {
            const auto& ins = b.function.code[i];
            if (ins.op == 0x7d) {
                if (match_span_member_ref(core, ins.operand, "Span`1", E::Var, true, core_span,
                                          "_reference", {0x06, 0x10, 0x13, 0x00}))
                    b.steps[i].field = FieldKind::SpanRef;
                else if (match_span_member_ref(core, ins.operand, "Span`1", E::Var, true, core_span,
                                               "_length", {0x06, 0x08}))
                    b.steps[i].field = FieldKind::SpanLen;
                else
                    require(false, "unexpected Span..ctor(ref T) field");
            }
        }
    }

    void bind_core_span_ctor_two() {
        const auto& m = find_method_by_sig(core, core_span, ".ctor", 0x1883, 0x0100,
                                           {0x20, 0x02, 0x01, 0x10, 0x13, 0x00, 0x08});
        decode_body(Id::CoreSpanCtorTwo, core, m, K::Void, {K::SpanRef, K::ByteRef, K::I32}, {}, 1u, true, K::Span);
        auto& b = at(Id::CoreSpanCtorTwo);
        for (size_t i = 0; i < b.function.code.size(); ++i) {
            const auto& ins = b.function.code[i];
            if (ins.op == 0x7d) {
                if (match_span_member_ref(core, ins.operand, "Span`1", E::Var, true, core_span,
                                          "_reference", {0x06, 0x10, 0x13, 0x00}))
                    b.steps[i].field = FieldKind::SpanRef;
                else if (match_span_member_ref(core, ins.operand, "Span`1", E::Var, true, core_span,
                                               "_length", {0x06, 0x08}))
                    b.steps[i].field = FieldKind::SpanLen;
                else
                    require(false, "unexpected Span..ctor(ref T, int) field");
            }
        }
    }

    void bind_core_memory_marshal_as_bytes() {
        std::vector<uint8_t> get_ref_sig{0x10, 0x01, 0x01, 0x10, 0x1e, 0x00, 0x15, 0x11};
        encode_coded(get_ref_sig, (core_span & mask) << 2);
        get_ref_sig.insert(get_ref_sig.end(), {0x01, 0x1e, 0x00});
        const auto& get_ref_m = find_method_by_sig(core, core_memory_marshal, "GetReference", 0x0096, 0x0000,
                                                   get_ref_sig);
        decode_body(Id::CoreMemoryMarshalGetRef, core, get_ref_m, K::U32Ref, {K::U32Span}, {});
        {
            auto& gb = at(Id::CoreMemoryMarshalGetRef);
            for (size_t i = 0; i < gb.function.code.size(); ++i) {
                const auto& ins = gb.function.code[i];
                if (ins.op == 0x7b) {
                    require(match_span_member_ref(core, ins.operand, "Span`1", E::MethodVar, true, core_span,
                                                  "_reference", {0x06, 0x10, 0x13, 0x00}),
                            "unexpected MemoryMarshal.GetReference field");
                    gb.steps[i].field = FieldKind::SpanRef;
                }
            }
        }

        std::vector<uint8_t> as_bytes_sig{0x10, 0x01, 0x01, 0x15, 0x11};
        encode_coded(as_bytes_sig, (core_span & mask) << 2);
        as_bytes_sig.insert(as_bytes_sig.end(), {0x01, 0x05, 0x15, 0x11});
        encode_coded(as_bytes_sig, (core_span & mask) << 2);
        as_bytes_sig.insert(as_bytes_sig.end(), {0x01, 0x1e, 0x00});
        const auto& as_bytes_m = find_method_by_sig(core, core_memory_marshal, "AsBytes", 0x0096, 0x0100,
                                                    as_bytes_sig);
        decode_body(Id::CoreMemoryMarshalAsBytes, core, as_bytes_m, K::Span, {K::U32Span}, {}, 4u);

        const auto& is_ref = find_method_by_sig(core, core_runtime_helpers, "IsReferenceOrContainsReferences",
                                                0x0096, 0x0000, {0x10, 0x01, 0x00, 0x02});
        const auto& as_m = find_method_by_sig(core, core_unsafe, "As", 0x0096, 0x0100,
                                              {0x10, 0x02, 0x01, 0x10, 0x1e, 0x01, 0x10, 0x1e, 0x00});
        const auto rt_handle = find_type(core, "System", "RuntimeTypeHandle");
        std::vector<uint8_t> from_handle_sig{0x00, 0x01, 0x12};
        encode_coded(from_handle_sig, (core_type & mask) << 2);
        from_handle_sig.push_back(0x11);
        encode_coded(from_handle_sig, (rt_handle & mask) << 2);
        const auto& from_handle = find_method_by_sig(core, core_type, "GetTypeFromHandle", 0x0096, 0x0000,
                                                     from_handle_sig);
        std::vector<uint8_t> throw_ptr_sig{0x00, 0x01, 0x01, 0x12};
        encode_coded(throw_ptr_sig, (core_type & mask) << 2);
        const auto& throw_ptr = find_method_by_sig(core, core_throw_helper, "ThrowInvalidTypeWithPointersNotSupported",
                                                   0x0093, 0x0000, throw_ptr_sig);

        register_service(Id::CoreIsRefOrContainsRef, core, is_ref, K::I32, {});
        register_service(Id::CoreTypeFromHandle, core, from_handle, K::TypeObj, {K::TypeHandle});
        register_service(Id::CoreThrowInvalidTypeWithPointers, core, throw_ptr, K::Void, {K::TypeObj});
        register_service(Id::CoreUnsafeAsU32ToByte, core, as_m, K::ByteRef, {K::U32Ref});
        bind_core_span_length(Id::CoreSpanU32Length, K::U32SpanRef);
        bind_core_span_ctor_two();

        auto& b = at(Id::CoreMemoryMarshalAsBytes);
        for (size_t i = 0; i < b.function.code.size(); ++i) {
            const auto& ins = b.function.code[i];
            if (ins.op == 0xd0 || ins.op == 0xfe1cu) {
                require((ins.operand >> 24) == 27 && blob_eq(core, 27, ins.operand & mask, 0, {0x1e, 0x00}),
                        "unexpected AsBytes TypeSpec");
                if (ins.op == 0xfe1cu) b.steps[i].width = 4u;
            } else if (ins.op == 0x28) {
                if (ins.operand == from_handle.token) {
                    b.steps[i].target = Id::CoreTypeFromHandle;
                } else if (ins.operand == throw_ptr.token) {
                    b.steps[i].target = Id::CoreThrowInvalidTypeWithPointers;
                } else if (match_span_member_ref(core, ins.operand, "Span`1", E::MethodVar, true, core_span,
                                                 "get_Length", {0x20, 0x00, 0x08})) {
                    b.steps[i].target = Id::CoreSpanU32Length;
                } else if ((ins.operand >> 24) == 43) {
                    const auto spec = metadata::read_method_spec(core.pe, core.tables, ins.operand, {0, 1});
                    if (spec.method_token == is_ref.token && spec.arguments.size() == 1 &&
                        spec.arguments[0].kind == E::MethodVar && spec.arguments[0].variable == 0) {
                        b.steps[i].target = Id::CoreIsRefOrContainsRef;
                    } else if (spec.method_token == get_ref_m.token && spec.arguments.size() == 1 &&
                               spec.arguments[0].kind == E::MethodVar && spec.arguments[0].variable == 0) {
                        b.steps[i].target = Id::CoreMemoryMarshalGetRef;
                    } else if (spec.method_token == as_m.token && spec.arguments.size() == 2 &&
                               spec.arguments[0].kind == E::MethodVar && spec.arguments[0].variable == 0 &&
                               spec.arguments[1].kind == E::U1) {
                        b.steps[i].target = Id::CoreUnsafeAsU32ToByte;
                    } else {
                        require(false, "unexpected AsBytes MethodSpec");
                    }
                } else {
                    require(false, "unexpected AsBytes call");
                }
            } else if (ins.op == 0x73) {
                require(match_span_member_ref(core, ins.operand, "Span`1", E::U1, true, core_span,
                                              ".ctor", {0x20, 0x02, 0x01, 0x10, 0x13, 0x00, 0x08}),
                        "unexpected AsBytes newobj");
                b.steps[i].target = Id::CoreSpanCtorTwo;
            }
        }
    }

    const Method& resolve_int32_inumber_method(std::string_view slot_name) const {
        // First check explicit MethodImpl on System.Int32 for INumberBase<Int32>::slot_name
        const auto& t = core.tables;
        const uint32_t int32_row = core_int32 & mask;
        std::vector<uint8_t> expected_iface{0x15, 0x12};
        encode_coded(expected_iface, (core_inumber_base & mask) << 2);
        expected_iface.insert(expected_iface.end(), {0x01, 0x08});
        const std::vector<uint8_t> iface_sig{0x00, 0x01, 0x02, 0x13, 0x00};
        for (uint32_t row = 1; row <= t.count(25); ++row) {
            if (t.get(25, row, 0) != int32_row) continue;
            const auto decl = t.get(25, row, 2);
            if ((decl & 1u) != 1u) continue;  // MemberRef
            const auto mr_rid = decl >> 1;
            if (!mr_rid || mr_rid > t.count(10)) continue;
            if (t.string(t.get(10, mr_rid, 1)) != slot_name || !blob_eq(core, 10, mr_rid, 2, iface_sig))
                continue;
            const auto parent = t.get(10, mr_rid, 0);
            if ((parent & 7u) != 4u || !blob_eq(core, 27, parent >> 3, 0, expected_iface)) continue;
            const auto body = t.get(25, row, 1);
            require((body & 1u) == 0u, "expected MethodDef body in MethodImpl");
            const uint32_t body_tok = 0x06000000u | (body >> 1);
            for (const auto& m : core.image.methods) {
                if (m.token == body_tok) {
                    require(core.owners.at(m.token) == core_int32 &&
                            (m.flags == 0x0091 || m.flags == 0x0096) && !m.impl_flags &&
                            blob_eq(core, 6, m.token & mask, 4, {0x00, 0x01, 0x02, 0x08}),
                            "invalid Int32 INumberBase explicit implementation");
                    return m;
                }
            }
            require(false, "missing MethodImpl target MethodDef");
        }
        // Otherwise resolve public static method directly on System.Int32 (implicit implementation)
        return find_method_by_sig(core, core_int32, slot_name, 0x0096, 0x0000, {0x00, 0x01, 0x02, 0x08});
    }

    void bind_core_throw_if_negative_or_zero() {
        const auto& is_neg_m = resolve_int32_inumber_method("IsNegative");
        const auto& is_zero_m = resolve_int32_inumber_method("IsZero");
        decode_body(Id::CoreInt32IsNegative, core, is_neg_m, K::I32, {K::I32}, {});
        decode_body(Id::CoreInt32IsZero, core, is_zero_m, K::I32, {K::I32}, {});

        const auto& sr_get = find_method_by_sig(core, core_sr, "GetResourceString", 0x0093, 0x0000,
                                                {0x00, 0x01, 0x0e, 0x0e});
        require(sr_get.rva && sr_get.il_size, "invalid CoreLib SR.GetResourceString");
        register_service(Id::CoreSrGetResourceString, core, sr_get, K::Text, {K::Text});

        const auto& sr_fmt = find_method_by_sig(core, core_sr, "Format", 0x0093, 0x0000,
                                                {0x00, 0x03, 0x0e, 0x0e, 0x1c, 0x1c});
        require(sr_fmt.rva && sr_fmt.il_size, "invalid CoreLib SR.Format");
        register_service(Id::CoreSrFormatTwo, core, sr_fmt, K::Text, {K::Text, K::Text, K::BoxInt});

        const auto& sr_prop = find_method_by_sig(core, core_sr, "get_ArgumentOutOfRange_Generic_MustBeNonNegativeNonZero",
                                                 0x0893, 0x0000, {0x00, 0x00, 0x0e});
        decode_body(Id::CoreSrMustBeNonNegativeNonZero, core, sr_prop, K::Text, {}, {});
        {
            auto& sb = at(Id::CoreSrMustBeNonNegativeNonZero);
            for (size_t i = 0; i < sb.function.code.size(); ++i) {
                const auto& ins = sb.function.code[i];
                if (ins.op == 0x72) {
                    sb.steps[i].literal = metadata::UserStringHeap(core.pe).read(ins.operand, sr_prop.il_offset + ins.il + 1, 256);
                } else if (ins.op == 0x28) {
                    require(ins.operand == sr_get.token, "unexpected SR getter call");
                    sb.steps[i].target = Id::CoreSrGetResourceString;
                }
            }
        }

        const auto& oor_ctor = find_method_by_sig(core, core_arg_oor_ex, ".ctor", 0x1886, 0x0000,
                                                  {0x20, 0x03, 0x01, 0x0e, 0x1c, 0x0e});
        require(oor_ctor.rva && oor_ctor.il_size, "invalid ArgumentOutOfRangeException..ctor");
        register_service(Id::CoreArgOutOfRangeCtor3, core, oor_ctor, K::Exception, {K::Text, K::BoxInt, K::Text});

        const auto& throw_helper_m = find_method_by_sig(core, core_arg_oor_ex, "ThrowNegativeOrZero", 0x0091, 0x0000,
                                                        {0x10, 0x01, 0x02, 0x01, 0x1e, 0x00, 0x0e});
        decode_body(Id::CoreThrowNegativeOrZero, core, throw_helper_m, K::Void, {K::I32, K::Text}, {});
        {
            auto& tb = at(Id::CoreThrowNegativeOrZero);
            for (size_t i = 0; i < tb.function.code.size(); ++i) {
                const auto& ins = tb.function.code[i];
                if (ins.op == 0x8c) {
                    require((ins.operand >> 24) == 27 && blob_eq(core, 27, ins.operand & mask, 0, {0x1e, 0x00}),
                            "unexpected ThrowNegativeOrZero box TypeSpec");
                } else if (ins.op == 0x28) {
                    if (ins.operand == sr_prop.token) tb.steps[i].target = Id::CoreSrMustBeNonNegativeNonZero;
                    else if (ins.operand == sr_fmt.token) tb.steps[i].target = Id::CoreSrFormatTwo;
                    else require(false, "unexpected ThrowNegativeOrZero call");
                } else if (ins.op == 0x73) {
                    require(ins.operand == oor_ctor.token, "unexpected ThrowNegativeOrZero newobj");
                    tb.steps[i].target = Id::CoreArgOutOfRangeCtor3;
                }
            }
        }

        const auto& guard_m = find_method_by_sig(core, core_arg_oor_ex, "ThrowIfNegativeOrZero", 0x0096, 0x0000,
                                                 {0x10, 0x01, 0x02, 0x01, 0x1e, 0x00, 0x0e});
        decode_body(Id::CoreThrowIfNegativeOrZero, core, guard_m, K::Void, {K::I32, K::Text}, {});
        {
            std::vector<uint8_t> iface_ts{0x15, 0x12};
            encode_coded(iface_ts, (core_inumber_base & mask) << 2);
            iface_ts.insert(iface_ts.end(), {0x01, 0x1e, 0x00});
            const std::vector<uint8_t> iface_sig{0x00, 0x01, 0x02, 0x13, 0x00};
            auto& gb = at(Id::CoreThrowIfNegativeOrZero);
            const auto& t = core.tables;
            for (size_t i = 0; i < gb.function.code.size(); ++i) {
                const auto& ins = gb.function.code[i];
                if (ins.op != 0x28) continue;
                if (ins.constraint) {
                    require((ins.constraint >> 24) == 27 &&
                            blob_eq(core, 27, ins.constraint & mask, 0, {0x1e, 0x00}) &&
                            (ins.operand >> 24) == 10,
                            "unexpected constrained call in ThrowIfNegativeOrZero");
                    const auto row = ins.operand & mask;
                    const auto parent = t.get(10, row, 0);
                    require((parent & 7u) == 4u && blob_eq(core, 27, parent >> 3, 0, iface_ts) &&
                            blob_eq(core, 10, row, 2, iface_sig),
                            "unexpected INumberBase slot in ThrowIfNegativeOrZero");
                    const auto name = t.string(t.get(10, row, 1));
                    if (name == "IsNegative") gb.steps[i].target = Id::CoreInt32IsNegative;
                    else if (name == "IsZero") gb.steps[i].target = Id::CoreInt32IsZero;
                    else require(false, "unexpected INumberBase method name");
                } else {
                    require((ins.operand >> 24) == 43, "unexpected ThrowIfNegativeOrZero call");
                    const auto spec = metadata::read_method_spec(core.pe, core.tables, ins.operand, {0, 1});
                    require(spec.method_token == throw_helper_m.token && spec.arguments.size() == 1 &&
                            spec.arguments[0].kind == E::MethodVar && spec.arguments[0].variable == 0,
                            "unexpected ThrowIfNegativeOrZero MethodSpec");
                    gb.steps[i].target = Id::CoreThrowNegativeOrZero;
                }
            }
        }
    }

    // ---- Binding Crypto entry points ----

    void bind_fixed_time_equals(const Method& m) {
        verify_crypto_entry_sig(m, 0x0096, 0x0048, [&](const auto& tree) {
            return tree.signature.children.size() == 3 &&
                   tree.signature.children[0].kind == E::Boolean &&
                   is_span_node(crypto, tree.signature.children[1], "ReadOnlySpan`1", E::U1, false, 0) &&
                   is_span_node(crypto, tree.signature.children[2], "ReadOnlySpan`1", E::U1, false, 0);
        });
        verify_locals(crypto, m, [](const auto& nodes) {
            return nodes.size() == 3 && nodes[0].kind == E::I4 && nodes[1].kind == E::I4 && nodes[2].kind == E::I4;
        });
        decode_body(Id::CryptoFixedTimeEquals, crypto, m, K::I32, {K::RoSpan, K::RoSpan}, {K::I32, K::I32, K::I32});
        bind_core_ro_span_length();
        bind_core_ro_span_item();

        auto& b = at(Id::CryptoFixedTimeEquals);
        const auto& t = crypto.tables;
        for (size_t i = 0; i < b.function.code.size(); ++i) {
            const auto& ins = b.function.code[i];
            if (ins.op != 0x28) continue;
            if (match_span_member_ref(crypto, ins.operand, "ReadOnlySpan`1", E::U1, false, 0,
                                      "get_Length", {0x20, 0x00, 0x08})) {
                b.steps[i].target = Id::CoreRoSpanLength;
            } else if ((ins.operand >> 24) == 10) {
                const auto row = ins.operand & mask;
                require(t.string(t.get(10, row, 1)) == "get_Item", "unexpected FixedTimeEquals call");
                const auto parent = t.get(10, row, 0);
                require((parent & 7u) == 4u, "unexpected FixedTimeEquals get_Item parent");
                const auto ts_node = metadata::read_type_spec(crypto.pe, t, 0x1b000000u | (parent >> 3), {0, 0}).type;
                require(is_span_node(crypto, ts_node, "ReadOnlySpan`1", E::U1, false, 0),
                        "unexpected FixedTimeEquals ReadOnlySpan TypeSpec");
                metadata::MethodSignatureReader reader(crypto.pe, t);
                const auto sig = reader.read(ins.operand, {1, 0});
                require(sig.signature.calling_convention == 0x20 && !sig.generic_arity &&
                        sig.signature.children.size() == 2 &&
                        is_byref_of(sig.signature.children[0], E::Var) &&
                        sig.signature.children[1].kind == E::I4,
                        "unexpected FixedTimeEquals get_Item signature");
                b.steps[i].target = Id::CoreRoSpanItem;
            } else {
                require(false, "unexpected FixedTimeEquals call token");
            }
        }
    }

    void bind_zero_memory(const Method& m) {
        verify_crypto_entry_sig(m, 0x0096, 0x0048, [&](const auto& tree) {
            return tree.signature.children.size() == 2 &&
                   tree.signature.children[0].kind == E::Void &&
                   is_span_node(crypto, tree.signature.children[1], "Span`1", E::U1, false, 0);
        });
        decode_body(Id::CryptoZeroMemory, crypto, m, K::Void, {K::Span}, {});
        bind_core_span_clear();

        auto& b = at(Id::CryptoZeroMemory);
        for (size_t i = 0; i < b.function.code.size(); ++i) {
            const auto& ins = b.function.code[i];
            if (ins.op == 0x28) {
                require(match_span_member_ref(crypto, ins.operand, "Span`1", E::U1, false, 0,
                                              "Clear", {0x20, 0x00, 0x01}),
                        "unexpected ZeroMemory call");
                b.steps[i].target = Id::CoreSpanClear;
            }
        }
    }

    void bind_crypto_get_bytes() {
        const auto& get_bytes = find_method_by_sig(crypto, crypto_rng_impl, "GetBytes", 0x0091, 0x0000,
                                                   {0x00, 0x02, 0x01, 0x0f, 0x05, 0x08});
        verify_locals(crypto, get_bytes, [&](const auto& nodes) {
            return nodes.size() == 1 && nodes[0].kind == E::ValueType && nodes[0].type_token == crypto_ntstatus;
        });
        decode_body(Id::CryptoGetBytes, crypto, get_bytes, K::Void, {K::BytePtr, K::I32}, {K::I32});

        std::vector<uint8_t> bcrypt_sig{0x00, 0x04, 0x11};
        encode_coded(bcrypt_sig, (crypto_ntstatus & mask) << 2);
        bcrypt_sig.insert(bcrypt_sig.end(), {0x18, 0x0f, 0x05, 0x08, 0x08});
        const auto& bcrypt_m = find_method_by_sig(crypto, crypto_bcrypt, "BCryptGenRandom", 0x2093, 0x0080,
                                                  bcrypt_sig);
        verify_impl_map(crypto, bcrypt_m, 0x0101, "BCryptGenRandom", "BCrypt.dll");
        register_service(Id::CryptoBCryptGenRandom, crypto, bcrypt_m, K::I32, {K::Native, K::BytePtr, K::I32, K::I32});

        const Method* create_ex_ptr = nullptr;
        {
            metadata::MethodSignatureReader reader(crypto.pe, crypto.tables);
            for (const auto& m : crypto.image.methods) {
                if (m.name != "CreateCryptographicException") continue;
                const auto it = crypto.owners.find(m.token);
                if (it == crypto.owners.end() || it->second != crypto_bcrypt) continue;
                const auto sig = reader.read(m.token);
                if (!sig.signature.calling_convention && !sig.generic_arity &&
                    sig.signature.children.size() == 2 &&
                    sig.signature.children[0].kind == E::Class &&
                    is_runtime_or_core_typeref(crypto, sig.signature.children[0].type_token,
                                               "System", "Exception") &&
                    sig.signature.children[1].kind == E::ValueType &&
                    sig.signature.children[1].type_token == crypto_ntstatus) {
                    require(!create_ex_ptr && m.flags == 0x0093 && !m.impl_flags && m.rva && m.il_size,
                            "invalid CreateCryptographicException MethodDef");
                    create_ex_ptr = &m;
                }
            }
        }
        require(create_ex_ptr != nullptr, "missing CreateCryptographicException MethodDef");
        const auto& create_ex_m = *create_ex_ptr;
        register_service(Id::CryptoCreateCryptoEx, crypto, create_ex_m, K::Exception, {K::I32});

        auto& b = at(Id::CryptoGetBytes);
        const auto& t = crypto.tables;
        for (size_t i = 0; i < b.function.code.size(); ++i) {
            const auto& ins = b.function.code[i];
            if (ins.op == 0x7e) {
                require((ins.operand >> 24) == 10, "expected MemberRef for IntPtr.Zero");
                const auto row = ins.operand & mask;
                const auto parent = t.get(10, row, 0);
                require((parent & 7u) == 1u &&
                        is_runtime_or_core_typeref(crypto, 0x01000000u | (parent >> 3), "System", "IntPtr") &&
                        t.string(t.get(10, row, 1)) == "Zero" &&
                        blob_eq(crypto, 10, row, 2, {0x06, 0x18}),
                        "unexpected GetBytes static field");
                b.steps[i].field = FieldKind::IntPtrZero;
            } else if (ins.op == 0x28) {
                if (ins.operand == bcrypt_m.token) b.steps[i].target = Id::CryptoBCryptGenRandom;
                else if (ins.operand == create_ex_m.token) b.steps[i].target = Id::CryptoCreateCryptoEx;
                else require(false, "unexpected GetBytes call");
            }
        }
    }

    void bind_crypto_fill_span() {
        const Method* fill_span = nullptr;
        metadata::MethodSignatureReader reader(crypto.pe, crypto.tables);
        for (const auto& m : crypto.image.methods) {
            if (m.name != "FillSpan") continue;
            const auto it = crypto.owners.find(m.token);
            if (it == crypto.owners.end() || it->second != crypto_rng_impl) continue;
            const auto tree = reader.read(m.token);
            if (!tree.signature.calling_convention && !tree.generic_arity &&
                tree.signature.children.size() == 2 && tree.signature.children[0].kind == E::Void &&
                is_span_node(crypto, tree.signature.children[1], "Span`1", E::U1, false, 0)) {
                require(!fill_span && m.flags == 0x0093 && !m.impl_flags, "invalid FillSpan MethodDef");
                fill_span = &m;
            }
        }
        require(fill_span != nullptr, "missing FillSpan MethodDef");
        verify_locals(crypto, *fill_span, [](const auto& nodes) {
            return nodes.size() == 1 && is_pinned_byte_ref(nodes[0]);
        });
        decode_body(Id::CryptoFillSpan, crypto, *fill_span, K::Void, {K::Span}, {K::PinnedRef});
        bind_core_span_length(Id::CoreSpanByteLength, K::SpanRef);
        bind_core_span_pinnable_ref();
        bind_crypto_get_bytes();

        auto& b = at(Id::CryptoFillSpan);
        const auto& get_bytes = *at(Id::CryptoGetBytes).method;
        for (size_t i = 0; i < b.function.code.size(); ++i) {
            const auto& ins = b.function.code[i];
            if (ins.op != 0x28) continue;
            if (match_span_member_ref(crypto, ins.operand, "Span`1", E::U1, false, 0,
                                      "get_Length", {0x20, 0x00, 0x08})) {
                b.steps[i].target = Id::CoreSpanByteLength;
            } else if (match_span_member_ref(crypto, ins.operand, "Span`1", E::U1, false, 0,
                                             "GetPinnableReference", {0x20, 0x00, 0x10, 0x13, 0x00})) {
                b.steps[i].target = Id::CoreSpanPinnableRef;
            } else if (ins.operand == get_bytes.token) {
                b.steps[i].target = Id::CryptoGetBytes;
            } else {
                require(false, "unexpected FillSpan call");
            }
        }
    }

    void bind_fill(const Method& m) {
        verify_crypto_entry_sig(m, 0x0096, 0x0000, [&](const auto& tree) {
            return tree.signature.children.size() == 2 &&
                   tree.signature.children[0].kind == E::Void &&
                   is_span_node(crypto, tree.signature.children[1], "Span`1", E::U1, false, 0);
        });
        decode_body(Id::CryptoFill, crypto, m, K::Void, {K::Span}, {});
        bind_crypto_fill_span();

        auto& b = at(Id::CryptoFill);
        const auto& fill_span = *at(Id::CryptoFillSpan).method;
        for (size_t i = 0; i < b.function.code.size(); ++i) {
            const auto& ins = b.function.code[i];
            if (ins.op == 0x28) {
                require(ins.operand == fill_span.token, "unexpected RandomNumberGenerator.Fill call");
                b.steps[i].target = Id::CryptoFillSpan;
            }
        }
    }

    void bind_get_int32_two(const Method& m) {
        verify_crypto_entry_sig(m, 0x0096, 0x0000, [](const auto& tree) {
            return tree.signature.children.size() == 3 &&
                   tree.signature.children[0].kind == E::I4 &&
                   tree.signature.children[1].kind == E::I4 &&
                   tree.signature.children[2].kind == E::I4;
        });
        verify_locals(crypto, m, [&](const auto& nodes) {
            return nodes.size() == 5 && nodes[0].kind == E::U4 && nodes[1].kind == E::U4 &&
                   nodes[2].kind == E::U4 &&
                   is_span_node(crypto, nodes[3], "Span`1", E::U1, false, 0) &&
                   nodes[4].kind == E::U4;
        });
        decode_body(Id::CryptoGetInt32Two, crypto, m, K::I32, {K::I32, K::I32},
                    {K::I32, K::I32, K::I32, K::Span, K::I32});

        const auto& sr_get = find_method_by_sig(crypto, crypto_sr, "GetResourceString", 0x0091, 0x0000,
                                                {0x00, 0x01, 0x0e, 0x0e});
        require(sr_get.rva && sr_get.il_size, "invalid Crypto SR.GetResourceString");
        register_service(Id::CryptoSrGetResourceString, crypto, sr_get, K::Text, {K::Text});

        const auto& sr_prop = find_method_by_sig(crypto, crypto_sr, "get_Argument_InvalidRandomRange",
                                                 0x0893, 0x0000, {0x00, 0x00, 0x0e});
        decode_body(Id::CryptoSrInvalidRange, crypto, sr_prop, K::Text, {}, {});
        {
            auto& sb = at(Id::CryptoSrInvalidRange);
            for (size_t i = 0; i < sb.function.code.size(); ++i) {
                const auto& ins = sb.function.code[i];
                if (ins.op == 0x72) {
                    sb.steps[i].literal = metadata::UserStringHeap(crypto.pe).read(ins.operand, sr_prop.il_offset + ins.il + 1, 256);
                } else if (ins.op == 0x28) {
                    require(ins.operand == sr_get.token, "unexpected Crypto SR getter call");
                    sb.steps[i].target = Id::CryptoSrGetResourceString;
                }
            }
        }

        const auto& arg_ex_ctor = find_method_by_sig(core, core_arg_ex, ".ctor", 0x1886, 0x0000,
                                                     {0x20, 0x01, 0x01, 0x0e});
        require(arg_ex_ctor.rva && arg_ex_ctor.il_size, "invalid CoreLib ArgumentException..ctor");
        register_service(Id::CoreArgExCtor, core, arg_ex_ctor, K::Exception, {K::Text});

        bind_core_span_ctor_one();
        bind_core_memory_marshal_as_bytes();
        bind_crypto_fill_span();

        auto& b = at(Id::CryptoGetInt32Two);
        const auto& fill_span = *at(Id::CryptoFillSpan).method;
        const auto& t = crypto.tables;
        for (size_t i = 0; i < b.function.code.size(); ++i) {
            const auto& ins = b.function.code[i];
            if (ins.op == 0x28) {
                if (ins.operand == sr_prop.token) {
                    b.steps[i].target = Id::CryptoSrInvalidRange;
                } else if (ins.operand == fill_span.token) {
                    b.steps[i].target = Id::CryptoFillSpan;
                } else if ((ins.operand >> 24) == 43) {
                    const auto spec = metadata::read_method_spec(crypto.pe, t, ins.operand, {0, 0});
                    require((spec.method_token >> 24) == 10 && spec.arguments.size() == 1 &&
                            spec.arguments[0].kind == E::U4,
                            "unexpected GetInt32 MethodSpec");
                    const auto row = spec.method_token & mask;
                    const auto parent = t.get(10, row, 0);
                    require((parent & 7u) == 1u &&
                            is_runtime_or_core_typeref(crypto, 0x01000000u | (parent >> 3),
                                                       "System.Runtime.InteropServices", "MemoryMarshal") &&
                            t.string(t.get(10, row, 1)) == "AsBytes",
                            "unexpected GetInt32 AsBytes MemberRef");
                    metadata::MethodSignatureReader reader(crypto.pe, t);
                    const auto sig = reader.read(spec.method_token);
                    require(sig.signature.calling_convention == 0x10 && sig.generic_arity == 1 &&
                            sig.signature.children.size() == 2 &&
                            is_span_node(crypto, sig.signature.children[0], "Span`1", E::U1, false, 0) &&
                            is_span_node(crypto, sig.signature.children[1], "Span`1", E::MethodVar, false, 0),
                            "unexpected GetInt32 AsBytes signature");
                    b.steps[i].target = Id::CoreMemoryMarshalAsBytes;
                } else {
                    require(false, "unexpected GetInt32(int, int) call");
                }
            } else if (ins.op == 0x73) {
                if (match_span_member_ref(crypto, ins.operand, "Span`1", E::U4, false, 0,
                                          ".ctor", {0x20, 0x01, 0x01, 0x10, 0x13, 0x00})) {
                    b.steps[i].target = Id::CoreSpanCtorOne;
                } else if ((ins.operand >> 24) == 10) {
                    const auto row = ins.operand & mask;
                    const auto parent = t.get(10, row, 0);
                    require((parent & 7u) == 1u &&
                            is_runtime_or_core_typeref(crypto, 0x01000000u | (parent >> 3),
                                                       "System", "ArgumentException") &&
                            t.string(t.get(10, row, 1)) == ".ctor" &&
                            blob_eq(crypto, 10, row, 2, {0x20, 0x01, 0x01, 0x0e}),
                            "unexpected GetInt32(int, int) newobj");
                    b.steps[i].target = Id::CoreArgExCtor;
                } else {
                    require(false, "unexpected GetInt32(int, int) newobj token");
                }
            }
        }
    }

    void bind_get_int32_one(const Method& m) {
        verify_crypto_entry_sig(m, 0x0096, 0x0000, [](const auto& tree) {
            return tree.signature.children.size() == 2 &&
                   tree.signature.children[0].kind == E::I4 &&
                   tree.signature.children[1].kind == E::I4;
        });
        decode_body(Id::CryptoGetInt32One, crypto, m, K::I32, {K::I32}, {});
        bind_core_throw_if_negative_or_zero();

        const auto& two_m = find_method_by_sig(crypto, crypto_rng, "GetInt32", 0x0096, 0x0000,
                                               {0x00, 0x02, 0x08, 0x08, 0x08});
        bind_get_int32_two(two_m);

        auto& b = at(Id::CryptoGetInt32One);
        const auto& t = crypto.tables;
        for (size_t i = 0; i < b.function.code.size(); ++i) {
            const auto& ins = b.function.code[i];
            if (ins.op == 0x72) {
                b.steps[i].literal = metadata::UserStringHeap(crypto.pe).read(ins.operand, m.il_offset + ins.il + 1, 256);
            } else if (ins.op == 0x28) {
                if (ins.operand == two_m.token) {
                    b.steps[i].target = Id::CryptoGetInt32Two;
                } else if ((ins.operand >> 24) == 43) {
                    const auto spec = metadata::read_method_spec(crypto.pe, t, ins.operand, {0, 0});
                    require((spec.method_token >> 24) == 10 && spec.arguments.size() == 1 &&
                            spec.arguments[0].kind == E::I4,
                            "unexpected GetInt32(int) MethodSpec");
                    const auto row = spec.method_token & mask;
                    const auto parent = t.get(10, row, 0);
                    require((parent & 7u) == 1u &&
                            is_runtime_or_core_typeref(crypto, 0x01000000u | (parent >> 3),
                                                       "System", "ArgumentOutOfRangeException") &&
                            t.string(t.get(10, row, 1)) == "ThrowIfNegativeOrZero" &&
                            blob_eq(crypto, 10, row, 2, {0x10, 0x01, 0x02, 0x01, 0x1e, 0x00, 0x0e}),
                            "unexpected GetInt32(int) ThrowIfNegativeOrZero MemberRef");
                    b.steps[i].target = Id::CoreThrowIfNegativeOrZero;
                } else {
                    require(false, "unexpected GetInt32(int) call");
                }
            }
        }
    }

    Cell invoke_edge(const Body& caller_body, const Instruction& ins, const Step& step,
                     Args child_args, Context& ctx, uint32_t depth) const {
        const auto target = step.target;
        const auto& callee_body = at(target);
        const auto& caller_img = caller_body.module->image;
        const auto& caller_m = *caller_body.method;
        const auto& callee_img = callee_body.module->image;
        const auto& callee_m = *callee_body.method;

        if (ctx.trace) ctx.trace(caller_img, caller_m, ins, callee_img, callee_m, nullptr);

        if (target < Id::ManagedCount) {
            if (depth <= 1 || !ctx.budget)
                throw ir::Error{7, caller_m.token, ins.il, "crypto call depth or budget limit", &caller_img};
            --ctx.budget;
            if (ctx.trace) ctx.trace(caller_img, caller_m, ins, callee_img, callee_m, "enter");
            try {
                const auto result = evaluate(target, child_args, &ctx, depth - 1);
                if (ctx.trace) ctx.trace(caller_img, caller_m, ins, callee_img, callee_m, "return");
                return result;
            } catch (...) {
                if (ctx.trace) ctx.trace(caller_img, caller_m, ins, callee_img, callee_m, "unwind");
                throw;
            }
        }

        // Audited service / intrinsic / P/Invoke / QCall boundary
        if (ctx.trace) ctx.trace(caller_img, caller_m, ins, callee_img, callee_m, "service");

        switch (target) {
        case Id::CryptoBCryptGenRandom: {
            const uint64_t alg = child_args[0].val;
            const auto& ptr = child_args[1];
            const int32_t len_i32 = static_cast<int32_t>(static_cast<uint32_t>(child_args[2].val));
            const uint32_t flags = static_cast<uint32_t>(child_args[3].val);
            if (alg != 0) throw ir::Error{3, caller_m.token, ins.il, "unsupported BCrypt algorithm handle", &caller_img};
            if (len_i32 < 0) throw ir::Error{3, caller_m.token, ins.il, "negative BCryptGenRandom length", &caller_img};
            const uint32_t count = static_cast<uint32_t>(len_i32);
            if (count > max_random_bytes)
                throw ir::Error{7, caller_m.token, ins.il, "BCryptGenRandom buffer limit", &caller_img};
            const uint32_t limit = domain_limit(ctx, ptr);
            if (count && (!ptr.writable || ptr.domain == Domain::None || ptr.domain == Domain::NullRef ||
                          ptr.val > limit || count > limit - ptr.val))
                throw ir::Error{3, caller_m.token, ins.il, "BCryptGenRandom buffer out of bounds", &caller_img};
            std::vector<uint8_t> tmp(count);
            uint8_t dummy = 0;
            const int32_t status = os_bcrypt_gen_random(count ? tmp.data() : &dummy, count, flags);
            if (status == 0) {
                for (uint32_t i = 0; i < count; ++i)
                    write_byte(ctx, ptr, i, tmp[i], caller_m, ins.il, &caller_img);
            }
            if (!tmp.empty()) {
                volatile uint8_t* wipe = tmp.data();
                for (size_t i = 0; i < tmp.size(); ++i) wipe[i] = 0;
            }
            return Cell{K::I32, Domain::None, static_cast<uint32_t>(status)};
        }
        case Id::CryptoCreateCryptoEx: {
            Cell ex{K::Exception};
            ex.actual = static_cast<uint32_t>(child_args[0].val);
            return ex;
        }
        case Id::CryptoSrGetResourceString: {
            const uint32_t id = ctx.resource(crypto, crypto.image, static_cast<uint32_t>(child_args[0].val));
            return Cell{K::Text, Domain::None, id};
        }
        case Id::CoreSrGetResourceString: {
            const uint32_t id = ctx.resource(core, core.image, static_cast<uint32_t>(child_args[0].val));
            return Cell{K::Text, Domain::None, id};
        }
        case Id::CoreSrFormatTwo: {
            const auto& pattern = ctx.strings.text(static_cast<uint32_t>(child_args[0].val));
            const auto& first = ctx.strings.text(static_cast<uint32_t>(child_args[1].val));
            const uint32_t second_bits = static_cast<uint32_t>(child_args[2].val);
            const auto formatted = linked_format(pattern, first, static_cast<uint8_t>(E::I4), second_bits, nullptr);
            return Cell{K::Text, Domain::None, ctx.strings.create(formatted)};
        }
        case Id::CoreArgExCtor: {
            Cell ex{K::Exception};
            ex.msg = static_cast<uint32_t>(child_args[0].val);
            return ex;
        }
        case Id::CoreArgOutOfRangeCtor3: {
            Cell ex{K::Exception};
            ex.len = static_cast<uint32_t>(child_args[0].val);     // paramName
            ex.actual = static_cast<uint32_t>(child_args[1].val);  // actualValue (boxed int32)
            ex.msg = static_cast<uint32_t>(child_args[2].val);     // message
            ex.has_actual = true;
            return ex;
        }
        case Id::CoreThrowIndexOutOfRange:
            throw ir::Error{6, caller_m.token, ins.il, "System.IndexOutOfRangeException", &caller_img};
        case Id::CoreUnsafeAddNInt:
        case Id::CoreUnsafeAddNUInt: {
            auto ref = child_args[0];
            const uint64_t delta = child_args[1].val;
            const uint32_t limit = domain_limit(ctx, ref);
            if (ref.val > limit || delta > limit - ref.val)
                throw ir::Error{3, caller_m.token, ins.il, "crypto Unsafe.Add out of bounds", &caller_img};
            ref.val += delta;
            return ref;
        }
        case Id::CoreUnsafeAddInt: {
            auto ref = child_args[0];
            const int64_t delta = static_cast<int32_t>(static_cast<uint32_t>(child_args[1].val));
            const int64_t next = static_cast<int64_t>(ref.val) + delta;
            const int64_t limit = static_cast<int64_t>(domain_limit(ctx, ref));
            if (next < 0 || next > limit)
                throw ir::Error{3, caller_m.token, ins.il, "crypto Unsafe.Add(int) out of bounds", &caller_img};
            ref.val = static_cast<uint64_t>(next);
            return ref;
        }
        case Id::CoreIsRefOrContainsRef:
            // Both byte and uint32 contain no GC references.
            return Cell{K::I32, Domain::None, 0u};
        case Id::CoreUnsafeAsByte:
            return child_args[0];
        case Id::CoreUnsafeAsU32ToByte: {
            auto ref = child_args[0];
            ref.kind = K::ByteRef;
            return ref;
        }
        case Id::CoreUnsafeWriteUnaligned: {
            const auto& ref = child_args[0];
            const uint8_t w = step.width;
            const uint64_t bits = (w == 2 || w == 4 || w == 8) ? child_args[1].val : 0u;
            for (uint8_t k = 0; k < w; ++k) {
                const uint8_t byte = k < 8 ? static_cast<uint8_t>((bits >> (k * 8u)) & 0xffu) : 0u;
                write_byte(ctx, ref, k, byte, caller_m, ins.il, &caller_img);
            }
            return {};
        }
        case Id::CoreUnsafeOpportunisticMisalignment:
            return Cell{K::Native, Domain::None, 0u};
        case Id::CoreUnsafeReadUnalignedByte: {
            const uint8_t v = read_byte(ctx, child_args[0], 0, caller_m, ins.il, &caller_img);
            return Cell{K::I32, Domain::None, v};
        }
        case Id::CoreBufferZeroQCall: {
            const auto& ptr = child_args[0];
            const uint64_t count = child_args[1].val;
            const uint32_t limit = domain_limit(ctx, ptr);
            if (count && (!ptr.writable || ptr.domain == Domain::None || ptr.domain == Domain::NullRef ||
                          ptr.val > limit || count > limit - ptr.val))
                throw ir::Error{3, caller_m.token, ins.il, "Buffer.ZeroMemoryInternal out of bounds", &caller_img};
            for (uint64_t i = 0; i < count; ++i)
                write_byte(ctx, ptr, i, 0u, caller_m, ins.il, &caller_img);
            return {};
        }
        case Id::CoreUnsafeNullRef:
            return Cell{K::ByteRef, Domain::NullRef, 0u};
        default:
            throw ir::Error{3, caller_m.token, ins.il, "unexpected crypto service execution", &caller_img};
        }
    }
};

Cell Program::evaluate(Id id, Args args, Context* ctx, uint32_t depth) const {
    const bool check = ctx == nullptr;
    const auto& b = at(id);
    const auto& fn = b.function;
    const auto& m = *b.method;
    const auto& code = fn.code;
    require(!code.empty(), "empty crypto IL body");

    std::array<Cell, max_locals> locals{};
    for (size_t i = 0; i < b.locals.size(); ++i) locals[i].kind = b.locals[i];
    for (size_t i = 0; i < b.parameters.size(); ++i) {
        if (check) args[i].kind = b.parameters[i];
        else require(args[i].kind == b.parameters[i], "crypto argument kind mismatch");
    }

    uint32_t local_u32_storage = 0;
    bool local_u32_bound = false;
    Cell self{};
    if (b.is_ctor) self.kind = b.ctor_result;

    std::vector<Stack> states(code.size());
    std::vector<uint8_t> seen(code.size(), 0);
    std::vector<uint32_t> worklist;
    Stack stack;
    seen[0] = 1;
    if (check) worklist.push_back(0);

    const auto merge = [&](uint32_t target) {
        if (!check) return;
        require(target < code.size(), "crypto branch target out of range");
        if (!seen[target]) {
            states[target] = stack;
            seen[target] = 1;
            worklist.push_back(target);
            return;
        }
        const auto& prev = states[target];
        require(prev.size == stack.size && prev.initialized == stack.initialized &&
                prev.pinned_live == stack.pinned_live,
                "crypto stack merge depth mismatch");
        for (size_t i = 0; i < stack.size; ++i)
            require(prev.cells[i].kind == stack.cells[i].kind, "crypto stack merge kind mismatch");
    };

    const auto push = [&](Cell c) { stack.push(c, m.max_stack); };

    uint32_t pc = 0;
    while (true) {
        if (check) {
            if (worklist.empty()) break;
            pc = worklist.back();
            worklist.pop_back();
            stack = states[pc];
        } else {
            if (pc >= code.size()) break;
            if (!ctx->budget)
                throw ir::Error{7, m.token, code[pc].il, "crypto execution budget exceeded", fn.origin};
            --ctx->budget;
        }

        const auto& ins = code[pc];
        const auto& step = b.steps[pc];
        const auto op = ins.op;
        uint32_t next = pc + 1;
        bool fallthrough = true;

        if (op == 0x00) {
            // nop
        } else if (op >= 0x02 && op <= 0x05) {
            const uint32_t idx = op - 0x02;
            require(idx < b.parameters.size(), "crypto ldarg out of range");
            push(args[idx]);
        } else if (op == 0x0e) {
            require(ins.operand < b.parameters.size(), "crypto ldarg.s out of range");
            push(args[ins.operand]);
        } else if (op == 0x0f) {
            require(ins.operand < b.parameters.size(), "crypto ldarga.s out of range");
            auto ref = args[ins.operand];
            if (ref.kind == K::RoSpan) ref.kind = K::RoSpanRef;
            else if (ref.kind == K::Span) ref.kind = K::SpanRef;
            else if (ref.kind == K::U32Span) ref.kind = K::U32SpanRef;
            else require(false, "unsupported crypto ldarga.s operand");
            push(ref);
        } else if (op == 0x10) {
            require(ins.operand < b.parameters.size(), "crypto starg.s out of range");
            args[ins.operand] = stack.pop(b.parameters[ins.operand]);
        } else if ((op >= 0x06 && op <= 0x09) || op == 0x11) {
            const uint32_t idx = op == 0x11 ? ins.operand : op - 0x06;
            require(idx < b.locals.size(), "crypto ldloc out of range");
            auto val = locals[idx];
            if (!check && id == Id::CryptoGetInt32Two && idx == 2 && local_u32_bound)
                val.val = local_u32_storage;
            push(val);
        } else if ((op >= 0x0a && op <= 0x0d) || op == 0x13) {
            const uint32_t idx = op == 0x13 ? ins.operand : op - 0x0a;
            require(idx < b.locals.size(), "crypto stloc out of range");
            if (b.locals[idx] == K::PinnedRef) {
                require(stack.size != 0, "empty stack for pinned stloc");
                const auto top_k = stack.cells[stack.size - 1].kind;
                if (top_k == K::ByteRef) {
                    auto v = stack.pop(K::ByteRef);
                    v.kind = K::PinnedRef;
                    locals[idx] = v;
                    stack.pinned_live = true;
                } else if (top_k == K::Native) {
                    const auto v = stack.pop(K::Native);
                    if (!check && v.val != 0)
                        throw ir::Error{3, m.token, ins.il, "nonzero unpin store", fn.origin};
                    locals[idx] = Cell{K::PinnedRef};
                    stack.pinned_live = false;
                } else {
                    require(false, "invalid pinned local store kind");
                }
            } else {
                locals[idx] = stack.pop(b.locals[idx]);
                if (!check && id == Id::CryptoGetInt32Two && idx == 2)
                    local_u32_storage = static_cast<uint32_t>(locals[idx].val);
            }
        } else if (op == 0x12) {
            require(ins.operand < b.locals.size(), "crypto ldloca.s out of range");
            if (b.locals[ins.operand] == K::Block16) {
                push(Cell{K::Block16Ref, Domain::None, ins.operand});
            } else if (b.locals[ins.operand] == K::Block64) {
                push(Cell{K::Block64Ref, Domain::None, ins.operand});
            } else if (id == Id::CryptoGetInt32Two && ins.operand == 2 && b.locals[2] == K::I32) {
                local_u32_bound = true;
                Cell ref{K::U32Ref, Domain::LocalU32, 0u};
                ref.writable = true;
                ref.local_u32 = &local_u32_storage;
                push(ref);
            } else {
                require(false, "unsupported crypto ldloca.s local");
            }
        } else if (op >= 0x15 && op <= 0x1e) {
            const int32_t c = static_cast<int32_t>(op) - 0x16;
            push(Cell{K::I32, Domain::None, static_cast<uint32_t>(c)});
        } else if (op == 0x1f || op == 0x20) {
            push(Cell{K::I32, Domain::None, ins.operand});
        } else if (op == 0x25) {
            require(stack.size != 0, "empty crypto dup");
            push(stack.cells[stack.size - 1]);
        } else if (op == 0x26) {
            require(stack.size != 0, "empty crypto pop");
            --stack.size;
        } else if (op == 0x72) {
            const uint32_t sid = check ? 0u : ctx->strings.create(step.literal);
            push(Cell{K::Text, Domain::None, sid});
        } else if (op == 0x47) {
            const auto ref = stack.pop(K::ByteRef);
            const uint8_t byte = check ? 0u : read_byte(*ctx, ref, 0, m, ins.il, fn.origin);
            push(Cell{K::I32, Domain::None, byte});
        } else if (op == 0x52) {
            const auto val = stack.pop(K::I32);
            const auto ref = stack.pop(K::ByteRef);
            if (!check) write_byte(*ctx, ref, 0, static_cast<uint8_t>(val.val & 0xffu), m, ins.il, fn.origin);
        } else if (op == 0x7e) {
            require(step.field == FieldKind::IntPtrZero, "unexpected crypto ldsfld");
            push(Cell{K::Native, Domain::None, 0u});
        } else if (op == 0x7b) {
            if (step.field == FieldKind::RoSpanLen) {
                const auto span = stack.pop(K::RoSpanRef);
                push(Cell{K::I32, Domain::None, span.len});
            } else if (step.field == FieldKind::RoSpanRef) {
                auto span = stack.pop(K::RoSpanRef);
                span.kind = K::ByteRef;
                push(span);
            } else if (step.field == FieldKind::SpanLen) {
                require(stack.size != 0, "empty stack for Span._length");
                const auto top_k = stack.cells[stack.size - 1].kind;
                require(top_k == K::SpanRef || top_k == K::U32SpanRef, "invalid Span._length receiver");
                const auto span = stack.pop(top_k);
                push(Cell{K::I32, Domain::None, span.len});
            } else if (step.field == FieldKind::SpanRef) {
                require(stack.size != 0, "empty stack for Span._reference");
                const auto top_k = stack.cells[stack.size - 1].kind;
                if (top_k == K::SpanRef) {
                    auto span = stack.pop(K::SpanRef);
                    span.kind = K::ByteRef;
                    push(span);
                } else if (top_k == K::U32SpanRef) {
                    auto span = stack.pop(K::U32SpanRef);
                    span.kind = K::U32Ref;
                    push(span);
                } else {
                    require(false, "invalid Span._reference receiver");
                }
            } else {
                require(false, "unexpected crypto ldfld");
            }
        } else if (op == 0x7d) {
            require(b.is_ctor, "stfld outside Span constructor");
            if (step.field == FieldKind::SpanRef) {
                const auto ref_k = b.ctor_result == K::U32Span ? K::U32Ref : K::ByteRef;
                const auto val = stack.pop(ref_k);
                stack.pop(b.parameters[0]);
                require(stack.initialized == 0, "duplicate Span._reference store");
                self = val;
                self.kind = b.ctor_result;
                stack.initialized = 1;
            } else if (step.field == FieldKind::SpanLen) {
                const auto len = stack.pop(K::I32);
                stack.pop(b.parameters[0]);
                require(stack.initialized == 1, "Span._length before _reference");
                self.len = static_cast<uint32_t>(len.val);
                stack.initialized = 3;
            } else {
                require(false, "unexpected crypto stfld");
            }
        } else if (op == 0xfe15u) {
            require(step.width == 16u || step.width == 64u, "unexpected crypto initobj");
            const auto ref = stack.pop(step.width == 16u ? K::Block16Ref : K::Block64Ref);
            const auto idx = static_cast<size_t>(ref.val);
            require(idx < b.locals.size(), "initobj local out of range");
            locals[idx] = Cell{step.width == 16u ? K::Block16 : K::Block64};
        } else if (op == 0xfe1cu) {
            require(step.width != 0, "unexpected crypto sizeof");
            push(Cell{K::I32, Domain::None, step.width});
        } else if (op == 0x8c) {
            const auto val = stack.pop(K::I32);
            push(Cell{K::BoxInt, Domain::None, static_cast<uint32_t>(val.val)});
        } else if (op == 0xd0) {
            push(Cell{K::TypeHandle});
        } else if (op == 0x6a) {
            const auto val = stack.pop(K::I32);
            const int64_t ext = static_cast<int32_t>(static_cast<uint32_t>(val.val));
            push(Cell{K::I64, Domain::None, static_cast<uint64_t>(ext)});
        } else if (op == 0xd3) {
            const auto val = stack.pop(K::I32);
            const int64_t ext = static_cast<int32_t>(static_cast<uint32_t>(val.val));
            push(Cell{K::Native, Domain::None, static_cast<uint64_t>(ext)});
        } else if (op == 0xe0) {
            require(stack.size != 0, "empty crypto conv.u");
            const auto top_k = stack.cells[stack.size - 1].kind;
            if (top_k == K::I32) {
                const auto v = stack.pop(K::I32);
                push(Cell{K::Native, Domain::None, static_cast<uint32_t>(v.val)});
            } else if (top_k == K::PinnedRef) {
                auto v = stack.pop(K::PinnedRef);
                v.kind = K::BytePtr;
                push(v);
            } else if (top_k == K::Native) {
                // no-op
            } else {
                require(false, "unsupported crypto conv.u operand");
            }
        } else if (op == 0x58 || op == 0x59 || op == 0x5a || op == 0x5b || op == 0x5e ||
                   op == 0x5f || op == 0x60 || op == 0x64 || op == 0xd8 || op == 0xfe01u || op == 0xfe04u) {
            require(stack.size >= 2, "crypto binary op underflow");
            const auto rk = stack.cells[stack.size - 1].kind;
            const auto lk = stack.cells[stack.size - 2].kind;
            if (op == 0x64) {
                // shr.un: shift count is I32; lhs is I32 or Native
                const auto shift = stack.pop(K::I32);
                require(lk == K::I32 || lk == K::Native, "invalid shr.un operand");
                const auto lhs = stack.pop(lk);
                if (lk == K::I32) {
                    const uint32_t s = static_cast<uint32_t>(shift.val) & 31u;
                    push(Cell{K::I32, Domain::None, static_cast<uint32_t>(lhs.val) >> s});
                } else {
                    const uint32_t s = static_cast<uint32_t>(shift.val) & 63u;
                    push(Cell{K::Native, Domain::None, lhs.val >> s});
                }
            } else if (op == 0xd8) {
                // mul.ovf on I32
                const auto rhs = stack.pop(K::I32);
                const auto lhs = stack.pop(K::I32);
                const int64_t prod = static_cast<int64_t>(static_cast<int32_t>(static_cast<uint32_t>(lhs.val))) *
                                     static_cast<int64_t>(static_cast<int32_t>(static_cast<uint32_t>(rhs.val)));
                if (!check && (prod < INT32_MIN || prod > INT32_MAX))
                    throw ir::Error{6, m.token, ins.il, "System.OverflowException", fn.origin};
                push(Cell{K::I32, Domain::None, static_cast<uint32_t>(static_cast<int32_t>(prod))});
            } else if (lk == K::I32 && rk == K::I32) {
                const uint32_t r = static_cast<uint32_t>(stack.pop(K::I32).val);
                const uint32_t l = static_cast<uint32_t>(stack.pop(K::I32).val);
                uint32_t res = 0;
                if (op == 0x58) res = l + r;
                else if (op == 0x59) res = l - r;
                else if (op == 0x5a) res = l * r;
                else if (op == 0x5b) {
                    if (!check && (!r || (static_cast<int32_t>(l) == INT32_MIN && static_cast<int32_t>(r) == -1)))
                        throw ir::Error{6, m.token, ins.il, "System.ArithmeticException", fn.origin};
                    res = check ? 0u : static_cast<uint32_t>(static_cast<int32_t>(l) / static_cast<int32_t>(r));
                } else if (op == 0x5f) res = l & r;
                else if (op == 0x60) res = l | r;
                else if (op == 0xfe01u) res = (l == r) ? 1u : 0u;
                else if (op == 0xfe04u) res = (static_cast<int32_t>(l) < static_cast<int32_t>(r)) ? 1u : 0u;
                else require(false, "unsupported crypto I32 binary op");
                push(Cell{K::I32, Domain::None, res});
            } else if ((lk == K::Native || lk == K::I32) && (rk == K::Native || rk == K::I32) &&
                       (lk == K::Native || rk == K::Native)) {
                const auto rv = stack.pop(rk);
                const auto lv = stack.pop(lk);
                const uint64_t r = rk == K::Native ? rv.val : static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(static_cast<uint32_t>(rv.val))));
                const uint64_t l = lk == K::Native ? lv.val : static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(static_cast<uint32_t>(lv.val))));
                uint64_t res = 0;
                if (op == 0x59) res = l - r;
                else if (op == 0x5a) res = l * r;
                else if (op == 0x5e) {
                    if (!check && !r) throw ir::Error{6, m.token, ins.il, "System.DivideByZeroException", fn.origin};
                    res = check ? 0u : (l % r);
                } else if (op == 0x5f) res = l & r;
                else require(false, "unsupported crypto Native binary op");
                push(Cell{K::Native, Domain::None, res});
            } else {
                require(false, "mismatched crypto binary operand kinds");
            }
        } else if (op == 0x28 || op == 0x73) {
            require(step.target != Id::Count, "unresolved crypto call target");
            const auto& child = at(step.target);
            Args values{};
            if (step.target == Id::CoreUnsafeWriteUnaligned) {
                require(step.width != 0, "missing WriteUnaligned width");
                const K val_k = step.width == 16u ? K::Block16 :
                                step.width == 64u ? K::Block64 :
                                step.width == 8u ? K::I64 : K::I32;
                values[1] = stack.pop(val_k);
                values[0] = stack.pop(K::ByteRef);
            } else {
                const bool ctor = (op == 0x73 && child.is_ctor);
                const size_t start = ctor ? 1u : 0u;
                for (size_t i = child.parameters.size(); i > start; --i)
                    values[i - 1] = stack.pop(child.parameters[i - 1]);
                if (ctor) values[0].kind = child.parameters[0];
            }
            const Cell out = check
                ? Cell{(op == 0x73 && child.is_ctor) ? child.ctor_result : child.result}
                : invoke_edge(b, ins, step, values, *ctx, depth);
            if (out.kind != K::Void) push(out);
        } else if (op == 0x2b || op == 0x38) {
            merge(ins.target);
            next = ins.target;
            fallthrough = false;
        } else if (op == 0x2c || op == 0x2d || op == 0x39 || op == 0x3a) {
            require(stack.size != 0, "empty crypto branch");
            const auto top_k = stack.cells[stack.size - 1].kind;
            require(top_k == K::I32 || top_k == K::Native, "invalid crypto branch operand");
            const auto cond = stack.pop(top_k);
            const bool truthy = top_k == K::I32 ? (static_cast<uint32_t>(cond.val) != 0u) : (cond.val != 0u);
            const bool taken = (op == 0x2d || op == 0x3a) ? truthy : !truthy;
            merge(ins.target);
            if (!check && taken) {
                next = ins.target;
                fallthrough = false;
            }
        } else if (op == 0x2e || op == 0x31 || op == 0x32 || op == 0x35 || op == 0x36 || op == 0x37 ||
                   op == 0x42) {
            require(stack.size >= 2, "crypto compare branch underflow");
            const auto rk = stack.cells[stack.size - 1].kind;
            const auto lk = stack.cells[stack.size - 2].kind;
            require(lk == rk && (lk == K::I32 || lk == K::Native), "invalid crypto compare branch kinds");
            const auto rv = stack.pop(rk);
            const auto lv = stack.pop(lk);
            bool taken = false;
            if (lk == K::I32) {
                const uint32_t lu = static_cast<uint32_t>(lv.val);
                const uint32_t ru = static_cast<uint32_t>(rv.val);
                const int32_t ls = static_cast<int32_t>(lu);
                const int32_t rs = static_cast<int32_t>(ru);
                if (op == 0x2e) taken = (lu == ru);
                else if (op == 0x31) taken = (ls <= rs);
                else if (op == 0x32) taken = (ls < rs);
                else if (op == 0x35 || op == 0x42) taken = (lu > ru);
                else if (op == 0x36) taken = (lu <= ru);
                else if (op == 0x37) taken = (lu < ru);
            } else {
                const uint64_t lu = lv.val;
                const uint64_t ru = rv.val;
                if (op == 0x35 || op == 0x42) taken = (lu > ru);
                else if (op == 0x36) taken = (lu <= ru);
                else if (op == 0x37) taken = (lu < ru);
                else require(false, "unsupported Native compare branch");
            }
            merge(ins.target);
            if (!check && taken) {
                next = ins.target;
                fallthrough = false;
            }
        } else if (op == 0x2a) {
            Cell ret{};
            if (b.is_ctor) {
                require(stack.initialized == 3 && !stack.size, "incomplete Span constructor");
                ret = self;
            } else {
                if (b.result != K::Void) ret = stack.pop(b.result);
                require(!stack.size, "crypto return stack not empty");
            }
            require(!stack.pinned_live, "crypto pinned local still live at return");
            if (!check) return ret;
            fallthrough = false;
        } else if (op == 0x7a) {
            const auto ex = stack.pop(K::Exception);
            require(!stack.size, "crypto throw stack not empty");
            if (!check) {
                const char* reason = id == Id::CryptoGetInt32Two ? "System.ArgumentException"
                                   : id == Id::CoreThrowNegativeOrZero ? "System.ArgumentOutOfRangeException"
                                   : "System.Security.Cryptography.CryptographicException";
                throw LinkedCrypto::Failure{{6, m.token, ins.il, reason, fn.origin},
                                            ex.len, ex.msg, ex.actual, ex.has_actual};
            }
            fallthrough = false;
        } else {
            require(false, "unsupported crypto IL instruction");
        }

        if (fallthrough) merge(next);
        if (!check) pc = next;
    }

    require(check, "crypto body fell off end without return");
    return {};
}

}  // namespace crypto_il

struct LinkedCrypto::Graph final : crypto_il::Program {
    using Program::Program;
};

LinkedCrypto::LinkedCrypto(const Module& crypto, const Module& core, uint32_t declaration)
    : graph_(std::make_shared<Graph>(crypto, core, declaration)) {}

const Method& LinkedCrypto::target() const { return *graph_->at(graph_->root).method; }
const Image& LinkedCrypto::image() const { return graph_->crypto.image; }
const Image& LinkedCrypto::core_image() const { return graph_->core.image; }
LinkedCrypto::Entry LinkedCrypto::entry() const { return graph_->entry; }
Signature LinkedCrypto::signature() const { return graph_->entry_signature(); }
size_t LinkedCrypto::bytes() const { return graph_->total_bytes; }

uint32_t LinkedCrypto::execute(const View* views, uint32_t arg0, uint32_t arg1,
                               StringPool& strings, uint64_t& budget, uint32_t depth,
                               const Trace& trace, const Resource& resource) const {
    crypto_il::Context ctx{views, strings, budget, trace, resource};
    crypto_il::Args args{};
    switch (graph_->entry) {
    case Entry::FixedTimeEquals: {
        crypto_il::Cell left{crypto_il::K::RoSpan, crypto_il::Domain::View0, 0u, views[0].count};
        crypto_il::Cell right{crypto_il::K::RoSpan, crypto_il::Domain::View1, 0u, views[1].count};
        args[0] = left;
        args[1] = right;
        break;
    }
    case Entry::ZeroMemory:
    case Entry::Fill: {
        crypto_il::Cell dst{crypto_il::K::Span, crypto_il::Domain::View0, 0u, views[0].count};
        dst.writable = views[0].writable;
        args[0] = dst;
        break;
    }
    case Entry::GetInt32One:
        args[0] = crypto_il::Cell{crypto_il::K::I32, crypto_il::Domain::None, arg0};
        break;
    case Entry::GetInt32Two:
        args[0] = crypto_il::Cell{crypto_il::K::I32, crypto_il::Domain::None, arg0};
        args[1] = crypto_il::Cell{crypto_il::K::I32, crypto_il::Domain::None, arg1};
        break;
    }
    const auto out = graph_->evaluate(graph_->root, args, &ctx, depth);
    return static_cast<uint32_t>(out.val);
}

}  // namespace novaclr::vm::typed
