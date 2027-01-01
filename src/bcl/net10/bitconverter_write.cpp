#include "bitconverter_write.h"

#include "base/floating.h"
#include "base/kernel.h"
#include "bcl/net10/intrinsic_call.h"
#include "bcl/net10/math_services.h"
#include "il/decode.h"
#include "ir/checked.h"
#include "types/instantiation.h"
#include "types/layout_table.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"

#include <cerrno>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace novaclr::bcl::net10 {
namespace {

using Id = std::uint32_t;
using ir::Kind;
using ir::ValueType;

constexpr std::uint64_t f64_mag = 0x7fffffffffffffffull;
constexpr std::uint64_t f64_exp = 0x7ff0000000000000ull;
constexpr std::uint64_t f64_qnan_bit = 0x0008000000000000ull;

constexpr std::uint32_t f32_mag = 0x7fffffffu;
constexpr std::uint32_t f32_exp = 0x7f800000u;
constexpr std::uint32_t f32_qnan_bit = 0x00400000u;

bool is_nan_f64(std::uint64_t bits) noexcept { return (bits & f64_mag) > f64_exp; }
bool is_nan_f32(std::uint32_t bits) noexcept { return (bits & f32_mag) > f32_exp; }

bool matches_hex(Bytes bytes, std::string_view hex) noexcept {
    constexpr char digits[] = "0123456789abcdef";
    if (hex.size() % 2u != 0u || bytes.size != hex.size() / 2u) {
        return false;
    }
    for (std::size_t i = 0; i < bytes.size; ++i) {
        if (digits[bytes.data[i] >> 4] != hex[2 * i] ||
            digits[bytes.data[i] & 15u] != hex[2 * i + 1]) {
            return false;
        }
    }
    return true;
}

bool target_corelib(const metadata::CliTables& tables) noexcept {
    return matches_hex(tables.guid(tables.column(1, 2)), "1676f84744ccdb4091dba39140060003");
}

enum class BitConverterArg1Mode : std::uint8_t {
    BoolNorm,
    ConvU2,
    ConvI2,
    Move,
    Move64,
    CopyI64,
    CopyValue,
};

struct BitConverterWriteRule {
    Id token;
    Id get_ref_offset;
    Id write_offset;
    Id size_const;  // 0 means ManagedOp::SizeOf(System.Half) at IL_0007
    BitConverterArg1Mode arg1_mode;
    std::uint8_t write_elem_code;  // 0 for CoreLib value types (Half, Int128, UInt128)
    std::string_view write_struct_name;
    std::string_view signature;
    std::string_view il;
};

constexpr BitConverterWriteRule kBitConverterWriteRules[] = {
    // bool -> normalizes to byte before WriteUnaligned<byte>
    {0x06000d13u, 0x0du, 0x17u, 1u, BitConverterArg1Mode::BoolNorm, 0x05u, "",
     "0002021511871c010502",
     "0f0028b900000a172f02162a0228a200002b0316fe03d2281e02002b172a"},
    {0x06000d15u, 0x0du, 0x13u, 2u, BitConverterArg1Mode::ConvU2, 0x03u, "",
     "0002021511871c010503",
     "0f0028b900000a182f02162a0228a200002b03281f02002b172a"},
    {0x06000d17u, 0x0du, 0x13u, 2u, BitConverterArg1Mode::ConvI2, 0x06u, "",
     "0002021511871c010506",
     "0f0028b900000a182f02162a0228a200002b03282002002b172a"},
    {0x06000d19u, 0x0du, 0x13u, 4u, BitConverterArg1Mode::Move, 0x08u, "",
     "0002021511871c010508",
     "0f0028b900000a1a2f02162a0228a200002b03282102002b172a"},
    {0x06000d1bu, 0x0du, 0x13u, 8u, BitConverterArg1Mode::CopyI64, 0x0au, "",
     "0002021511871c01050a",
     "0f0028b900000a1e2f02162a0228a200002b03282202002b172a"},
    {0x06000d1du, 0x0eu, 0x14u, 16u, BitConverterArg1Mode::CopyValue, 0x00u, "Int128",
     "0002021511871c01051185c0",
     "0f0028b900000a1f102f02162a0228a200002b03282302002b172a"},
    {0x06000d1fu, 0x0du, 0x13u, 2u, BitConverterArg1Mode::ConvU2, 0x07u, "",
     "0002021511871c010507",
     "0f0028b900000a182f02162a0228a200002b03282402002b172a"},
    {0x06000d21u, 0x0du, 0x13u, 4u, BitConverterArg1Mode::Move, 0x09u, "",
     "0002021511871c010509",
     "0f0028b900000a1a2f02162a0228a200002b0328a300002b172a"},
    {0x06000d23u, 0x0du, 0x13u, 8u, BitConverterArg1Mode::CopyI64, 0x0bu, "",
     "0002021511871c01050b",
     "0f0028b900000a1e2f02162a0228a200002b0328a500002b172a"},
    {0x06000d25u, 0x0eu, 0x14u, 16u, BitConverterArg1Mode::CopyValue, 0x00u, "UInt128",
     "0002021511871c010511882c",
     "0f0028b900000a1f102f02162a0228a200002b03282502002b172a"},
    {0x06000d27u, 0x12u, 0x18u, 0u, BitConverterArg1Mode::CopyValue, 0x00u, "Half",
     "0002021511871c0105118564",
     "0f0028b900000afe1c590100022f02162a0228a200002b03282602002b172a"},
    {0x06000d29u, 0x0du, 0x13u, 4u, BitConverterArg1Mode::Move64, 0x0cu, "",
     "0002021511871c01050c",
     "0f0028b900000a1a2f02162a0228a200002b03282702002b172a"},
    {0x06000d2bu, 0x0du, 0x13u, 8u, BitConverterArg1Mode::Move64, 0x0du, "",
     "0002021511871c01050d",
     "0f0028b900000a1e2f02162a0228a200002b03282802002b172a"},
};

const BitConverterWriteRule* match_bitconverter_write_rule(const types::BindingScope& scope,
                                                           types::Definition caller) {
    if (scope.core_library() != caller.image || !scope.is_framework(caller.image) ||
        (caller.token >> 24) != 6u) {
        return nullptr;
    }
    const auto& image = scope.image(caller.image);
    const auto& tables = image.tables();
    const auto rid = caller.token & 0x00ffffffu;
    if (!rid || rid > tables.rows(6) || !target_corelib(tables)) {
        return nullptr;
    }
    const auto info = image.method(caller.token);
    if (info.flags != 0x96u || info.impl_flags != 0u || info.rva == 0 ||
        info.parameter_count != 2u || info.name != "TryWriteBytes" ||
        tables.string(tables.column(info.owner, 2)) != "System" ||
        tables.string(tables.column(info.owner, 1)) != "BitConverter") {
        return nullptr;
    }
    for (const auto& rule : kBitConverterWriteRules) {
        if (rule.token != caller.token) continue;
        if (!matches_hex(info.signature, rule.signature)) return nullptr;
        const auto body = image.body(caller.token);
        if (body.has_eh || body.local_signature != 0 || !matches_hex(body.il, rule.il)) {
            return nullptr;
        }
        return &rule;
    }
    return nullptr;
}

Kind kind_for_write_code(std::uint8_t code) noexcept {
    switch (code) {
    case 0x00u: return Kind::Value;
    case 0x03u: case 0x05u: case 0x06u: case 0x07u: case 0x08u: case 0x09u: return Kind::I32;
    case 0x0au: case 0x0bu: return Kind::I64;
    case 0x0cu: return Kind::F32;
    case 0x0du: return Kind::F64;
    default: return Kind::Void;
    }
}

Kind kind_for_int_primitive(std::uint8_t code) noexcept {
    if (code >= 0x03u && code <= 0x09u) return Kind::I32;
    if (code == 0x0au || code == 0x0bu) return Kind::I64;
    if (code == 0x18u || code == 0x19u) return Kind::NativeInt;
    return Kind::Void;
}

void require_site(bool ok, const char* detail) {
    if (!ok) {
        throw Failure{Error::InternalError, detail};
    }
}

struct SinCosShape {
    bool single = false;
    types::TypeId elem_type = 0;
    types::TypeId tuple_type = 0;
    std::uint32_t elem_bytes = 0;
};

bool verify_sincos_shape(const types::InstantiationTable& table,
                         const ir::ManagedBinding& binding, SinCosShape& out) {
    if (!intrinsic_call::static_call(binding) || !binding.symbol ||
        binding.parameters.size() != 1u || binding.value.readonly_byref) {
        return false;
    }
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || !scope.is_framework(*core)) return false;
    const auto& target = table.method(binding.symbol);
    const auto desc = classify_math_sincos(scope, target.definition);
    if (desc.op != MathOp::SinCos || desc.arity != 1u ||
        !target.arguments.empty() || target.parameters.size() != 1u || !target.result) {
        return false;
    }
    const std::uint8_t elem_code = desc.single ? 0x0cu : 0x0du;
    const auto elem_type = target.parameters.front();
    if (!elem_type || table.type(elem_type).element != elem_code ||
        !table.type(elem_type).arguments.empty() || table.type(elem_type).open_definition) {
        return false;
    }
    const ValueType expected_param{desc.single ? Kind::F32 : Kind::F64, elem_type};
    if (!(binding.parameters.front() == expected_param)) {
        return false;
    }
    const auto tuple_type = target.result;
    const auto& tuple_info = table.type(tuple_type);
    const auto vt2_def = scope.find_type(*core, "System", "ValueTuple`2");
    if (tuple_info.element != 0u || tuple_info.open_definition ||
        tuple_info.definition != vt2_def || tuple_info.arguments.size() != 2u ||
        tuple_info.arguments[0] != elem_type || tuple_info.arguments[1] != elem_type ||
        !table.is_value_type(tuple_type)) {
        return false;
    }
    if (!(binding.value == ValueType{Kind::Value, tuple_type})) {
        return false;
    }
    out = {desc.single, elem_type, tuple_type, desc.single ? 4u : 8u};
    return true;
}

bool locate_sincos_fields(types::InstantiationTable& table, types::LayoutTable& layouts,
                          const SinCosShape& shape, std::uint32_t& sin_offset,
                          std::uint32_t& cos_offset) {
    const auto& storage = layouts.storage(shape.tuple_type);
    const auto& stack = layouts.stack(shape.tuple_type);
    if (storage.kind() != types::StorageKind::Value ||
        storage.size_bytes() != 2u * shape.elem_bytes ||
        !storage.reference_offsets().empty() || storage.contains_functions() ||
        !stack.borrow_offsets.empty()) {
        return false;
    }
    const auto& scope = table.scope();
    types::FieldId item1 = 0;
    types::FieldId item2 = 0;
    for (const auto fid : table.instance_fields(shape.tuple_type)) {
        const auto& finfo = table.field(fid);
        if (finfo.value != shape.elem_type) return false;
        const auto& tables = scope.image(finfo.definition.image).tables();
        const auto name = tables.string(tables.column(finfo.definition.token, 1));
        if (name == "Item1") {
            if (item1) return false;
            item1 = fid;
        } else if (name == "Item2") {
            if (item2) return false;
            item2 = fid;
        } else {
            return false;
        }
    }
    if (!item1 || !item2) return false;
    sin_offset = layouts.field_offset(item1);
    cos_offset = layouts.field_offset(item2);
    return sin_offset + shape.elem_bytes <= storage.size_bytes() &&
           cos_offset + shape.elem_bytes <= storage.size_bytes() &&
           sin_offset != cos_offset &&
           (sin_offset % shape.elem_bytes) == 0u &&
           (cos_offset % shape.elem_bytes) == 0u;
}

bool matches_direct_static_call_site(const types::InstantiationTable& table, Id caller,
                                     Id il_offset, Id symbol) {
    if (!caller || !symbol) return false;
    const auto& source = table.method(caller);
    const auto& target = table.method(symbol);
    const auto& scope = table.scope();
    const auto caller_img = source.definition.image;
    const auto& image = scope.image(caller_img);
    const auto body = image.body(source.definition.token);
    for (const auto& ins : il::decode(body.il)) {
        if (ins.il_offset != il_offset) continue;
        if (ins.code != il::Code::Call || !ins.prefixes.empty()) return false;
        const auto tag = ins.operand >> 24;
        if (tag == 0x06u) {
            return caller_img == target.definition.image &&
                   ins.operand == target.definition.token;
        }
        if (tag == 0x0au) {
            const auto parent_tag = image.tables().column(ins.operand, 0) & 7u;
            return (parent_tag == 0u || parent_tag == 1u) &&
                   scope.method(caller_img, ins.operand) == target.definition;
        }
        return false;
    }
    return false;
}

struct FloatToIntShape {
    bool single = false;
    std::uint8_t dst_code = 0;
    types::TypeId dst_type = 0;
};

bool verify_float_to_int_shape(const types::InstantiationTable& table, Id caller,
                               const ir::ManagedBinding& binding, FloatToIntShape& out) {
    if (!caller || !intrinsic_call::static_call(binding) || binding.symbol != caller ||
        binding.parameters.size() != 1u || binding.value.readonly_byref) {
        return false;
    }
    const auto& target = table.method(binding.symbol);
    const auto desc = classify_float_to_int_native(table.scope(), target.definition);
    if (!desc.matched || target.arguments.size() != 1u || target.parameters.size() != 1u ||
        target.result != target.arguments.front()) {
        return false;
    }
    const std::uint8_t src_code = desc.single ? 0x0cu : 0x0du;
    const auto src_type = target.parameters.front();
    if (!src_type || table.type(src_type).element != src_code ||
        !table.type(src_type).arguments.empty() || table.type(src_type).open_definition) {
        return false;
    }
    const ValueType expected_param{desc.single ? Kind::F32 : Kind::F64, src_type};
    if (!(binding.parameters.front() == expected_param)) {
        return false;
    }
    const auto dst_type = target.arguments.front();
    if (!dst_type) return false;
    const auto& dst_info = table.type(dst_type);
    if (dst_info.open_definition || !dst_info.arguments.empty() ||
        !is_float_to_int_native_primitive(dst_info.element)) {
        return false;
    }
    const auto dst_kind = kind_for_int_primitive(dst_info.element);
    if (dst_kind == Kind::Void || !(binding.value == ValueType{dst_kind, dst_type})) {
        return false;
    }
    out = {desc.single, dst_info.element, dst_type};
    return true;
}

bool valid_int_primitive_width(std::uint8_t code, std::uint32_t size) noexcept {
    switch (code) {
    case 0x04u: case 0x05u: return size == 1u;
    case 0x03u: case 0x06u: case 0x07u: return size == 2u;
    case 0x08u: case 0x09u: return size == 4u;
    case 0x0au: case 0x0bu: return size == 8u;
    case 0x18u: case 0x19u: return size == 4u || size == 8u;
    default: return false;
    }
}

// Deterministic, UB-free IEEE-754 float/double -> primitive integer conversion
// matching live .NET 10.0.14 CoreCLR ConvertToIntegerNative<T> bit-for-bit.
std::uint64_t convert_float_to_int_native_bits(double x, std::uint8_t dst_code,
                                               std::uint32_t dst_size) noexcept {
    const auto signed32 = [](double v) noexcept -> std::uint32_t {
        if (std::isnan(v) || v <= -2147483648.0 || v >= 2147483648.0) {
            return 0x80000000u;
        }
        return static_cast<std::uint32_t>(static_cast<std::int32_t>(v));
    };
    const auto signed64 = [](double v) noexcept -> std::uint64_t {
        if (std::isnan(v) || v <= -9223372036854775808.0 || v >= 9223372036854775808.0) {
            return 0x8000000000000000ull;
        }
        return static_cast<std::uint64_t>(static_cast<std::int64_t>(v));
    };
    const auto unsigned32 = [](double v) noexcept -> std::uint32_t {
        if (std::isnan(v) || v <= 0.0) {
            return 0u;
        }
        if (v >= 4294967296.0) {
            return 0xffffffffu;
        }
        return static_cast<std::uint32_t>(v);
    };
    const auto unsigned64 = [](double v) noexcept -> std::uint64_t {
        if (std::isnan(v) || v <= 0.0) {
            return 0ull;
        }
        if (v >= 18446744073709551616.0) {
            return 0xffffffffffffffffull;
        }
        return static_cast<std::uint64_t>(v);
    };

    switch (dst_code) {
    case 0x04u: {  // sbyte
        const auto r = signed32(x) & 0xffu;
        return static_cast<std::uint32_t>((r ^ 0x80u) - 0x80u);
    }
    case 0x05u:  // byte
        return signed32(x) & 0xffu;
    case 0x06u: {  // short
        const auto r = signed32(x) & 0xffffu;
        return static_cast<std::uint32_t>((r ^ 0x8000u) - 0x8000u);
    }
    case 0x03u:  // char
    case 0x07u:  // ushort
        return signed32(x) & 0xffffu;
    case 0x08u:  // int
        return signed32(x);
    case 0x09u:  // uint (saturating)
        return unsigned32(x);
    case 0x0au:  // long
        return signed64(x);
    case 0x0bu:  // ulong (saturating)
        return unsigned64(x);
    case 0x18u:  // nint
        if (dst_size == 4u) {
            const auto low = static_cast<std::uint64_t>(signed32(x));
            return low | ((low & 0x80000000ull) ? 0xffffffff00000000ull : 0ull);
        }
        return signed64(x);
    case 0x19u:  // nuint (saturating)
        return dst_size == 4u ? static_cast<std::uint64_t>(unsigned32(x)) : unsigned64(x);
    default:
        return 0;
    }
}

struct BitConverterWriteContext {
    const BitConverterWriteRule* rule = nullptr;
    Id core = 0;
    types::Definition span_def{};
    types::Definition mm_def{};
    types::TypeId span_t = 0;
    types::TypeId byte_t = 0;
    types::TypeId bool_t = 0;
    types::TypeId arg1_t = 0;
    types::TypeId write_elem_t = 0;
    Kind expected_kind = Kind::Void;
    bool is_bool = false;
    bool has_size_site = false;
    bool has_arg1_copy = false;
    bool val_arg = false;
    Id write_site_idx = 0;
};

bool resolve_bitconverter_write_context(const types::InstantiationTable& table, Id caller,
                                        types::Definition caller_definition,
                                        BitConverterWriteContext& out) {
    if (!caller) return false;
    const auto& source = table.method(caller);
    if (source.definition != caller_definition || !source.arguments.empty() ||
        source.parameters.size() != 2u || !source.result) {
        return false;
    }
    const auto& scope = table.scope();
    const auto* rule = match_bitconverter_write_rule(scope, caller_definition);
    if (!rule) return false;
    const auto core = scope.core_library();
    if (!core || !scope.is_framework(*core)) return false;

    const auto span_def = scope.find_type(*core, "System", "Span`1");
    const auto mm_def = scope.find_type(*core, "System.Runtime.InteropServices", "MemoryMarshal");
    const auto span_t = source.parameters[0];
    const auto arg1_t = source.parameters[1];
    const auto bool_t = source.result;
    if (!span_t || !arg1_t || !bool_t) return false;

    const auto& span_info = table.type(span_t);
    if (span_info.element != 0u || span_info.open_definition ||
        span_info.definition != span_def || span_info.arguments.size() != 1u ||
        !table.is_value_type(span_t)) {
        return false;
    }
    const auto byte_t = span_info.arguments.front();
    if (!byte_t || table.type(byte_t).element != 0x05u ||
        !table.type(byte_t).arguments.empty() || table.type(byte_t).open_definition) {
        return false;
    }
    const auto& bool_info = table.type(bool_t);
    if (bool_info.element != 0x02u || !bool_info.arguments.empty() || bool_info.open_definition) {
        return false;
    }

    const bool is_bool = rule->arg1_mode == BitConverterArg1Mode::BoolNorm;
    const auto write_elem_t = is_bool ? byte_t : arg1_t;
    const auto& arg1_info = table.type(arg1_t);
    if (is_bool) {
        if (arg1_info.element != 0x02u || !arg1_info.arguments.empty() || arg1_info.open_definition) {
            return false;
        }
    } else if (rule->write_elem_code != 0u) {
        if (arg1_info.element != rule->write_elem_code || !arg1_info.arguments.empty() ||
            arg1_info.open_definition) {
            return false;
        }
    } else {
        const auto expected_def = scope.find_type(*core, "System", rule->write_struct_name);
        if (arg1_info.element != 0u || arg1_info.open_definition ||
            !arg1_info.arguments.empty() || arg1_info.definition != expected_def ||
            !table.is_value_type(arg1_t)) {
            return false;
        }
    }

    const auto expected_kind = kind_for_write_code(rule->write_elem_code);
    if (expected_kind == Kind::Void) return false;
    const bool has_size_site = rule->size_const == 0u;
    const bool has_arg1_copy = rule->arg1_mode == BitConverterArg1Mode::CopyI64 ||
                               rule->arg1_mode == BitConverterArg1Mode::CopyValue;
    const Id ret0_site = has_size_site ? 3u : 2u;
    const Id getref_site = ret0_site + 2u;
    const Id write_site_idx = getref_site + (has_arg1_copy ? 2u : 1u);

    out = {rule, *core, span_def, mm_def, span_t, byte_t, bool_t, arg1_t, write_elem_t,
           expected_kind, is_bool, has_size_site, has_arg1_copy,
           expected_kind == Kind::Value, write_site_idx};
    return true;
}

bool no_switch_metadata(const ir::ManagedSite& site) noexcept {
    return site.switch_targets.empty() &&
           site.switch_selector == UINT64_C(0x100000000) &&
           site.switch_fallthrough == UINT32_MAX;
}

bool exact_roots(const std::vector<ir::Root>& roots, const ir::Root* expected,
                 std::size_t expected_count) noexcept {
    if (roots.size() != expected_count) return false;
    for (std::size_t i = 0; i < expected_count; ++i) {
        std::size_t matches = 0;
        for (const auto& root : roots) {
            if (root.slot == expected[i].slot) {
                if (!(root.value == expected[i].value)) return false;
                ++matches;
            }
        }
        if (matches != 1u) return false;
    }
    return true;
}

bool exact_base_roots(const BitConverterWriteContext& ctx, const std::vector<ir::Root>& roots,
                      const ir::Root* extra1 = nullptr,
                      const ir::Root* extra2 = nullptr) noexcept {
    ir::Root expected[4];
    std::size_t count = 0;
    expected[count++] = {0u, ValueType{Kind::Value, ctx.span_t, false}};
    if (ctx.val_arg) {
        expected[count++] = {1u, ValueType{Kind::Value, ctx.arg1_t, false}};
    }
    if (extra1) expected[count++] = *extra1;
    if (extra2) expected[count++] = *extra2;
    return exact_roots(roots, expected, count);
}

bool valid_bitconverter_write_site_single(const types::InstantiationTable& table, Id caller,
                                          const BitConverterWriteContext& ctx,
                                          const ir::ManagedSite& site) {
    if (site.op != ir::ManagedOp::Call ||
        site.binding.service != static_cast<Id>(Service::WriteUnaligned) ||
        !supports_service(Service::WriteUnaligned) ||
        !intrinsic_call::static_call(site.binding) ||
        site.il_offset != ctx.rule->write_offset ||
        site.source != 2u || site.count != 2u || site.destination != 0u ||
        site.binding.parameters.size() != 2u ||
        !(site.result == ValueType{}) || !(site.result == site.binding.value) ||
        !no_switch_metadata(site)) {
        return false;
    }

    const auto& target = table.method(site.binding.symbol);
    if (target.definition != types::Definition{ctx.core, 0x0600837bu} ||
        target.arguments.size() != 1u || target.arguments.front() != ctx.write_elem_t ||
        target.parameters.size() != 2u) {
        return false;
    }
    const ValueType byte_ref{Kind::ByRef, ctx.byte_t, false};
    const ValueType elem_param{ctx.expected_kind, ctx.write_elem_t, false};
    ir::ManagedBinding expected_binding{};
    expected_binding.symbol = site.binding.symbol;
    expected_binding.service = static_cast<Id>(Service::WriteUnaligned);
    expected_binding.parameters = {byte_ref, elem_param};
    if (!(site.binding == expected_binding)) {
        return false;
    }

    const ir::Root slot2{2u, byte_ref};
    const ir::Root slot3{3u, elem_param};
    if (!exact_base_roots(ctx, site.roots, &slot2, ctx.val_arg ? &slot3 : nullptr)) {
        return false;
    }

    return intrinsic_call::call_operand(table, caller, site.il_offset, site.binding.symbol) != 0u;
}

bool valid_bitconverter_write_body_impl(const types::InstantiationTable& table, Id caller,
                                        const BitConverterWriteContext& ctx,
                                        const ir::CheckedMethod& checked) {
    const Id ins_count = ctx.is_bool ? 15u : 12u;
    const Id blk2_count = ctx.is_bool ? 9u : 6u;
    const Id slot_count = ctx.is_bool ? 5u : 4u;
    const Id site_count = 7u + (ctx.has_size_site ? 1u : 0u) + (ctx.has_arg1_copy ? 1u : 0u);

    if (checked.argument_count != 2u || checked.local_count != 0u ||
        checked.slot_count != slot_count || checked.init_locals || !checked.returns_value ||
        !checked.regions.empty() || !checked.locals.empty() || !checked.proofs.empty() ||
        checked.blocks.size() != 3u ||
        checked.blocks[0].first != 0u || checked.blocks[0].count != 4u ||
        checked.blocks[0].stack_height != 0u ||
        checked.blocks[1].first != 4u || checked.blocks[1].count != 2u ||
        checked.blocks[1].stack_height != 0u ||
        checked.blocks[2].first != 6u || checked.blocks[2].count != blk2_count ||
        checked.blocks[2].stack_height != 0u ||
        checked.instructions.size() != ins_count || checked.sites.size() != site_count) {
        return false;
    }

    const ValueType span_val{Kind::Value, ctx.span_t, false};
    const ValueType span_ref{Kind::ByRef, ctx.span_t, false};
    const ValueType byte_ref{Kind::ByRef, ctx.byte_t, false};
    const ValueType bool_val{Kind::I32, ctx.bool_t, false};
    const auto& core_image = table.scope().image(ctx.core);

    const auto check_ins = [](const ir::Instruction& ins, ir::Op op, Id x, Id y, Id z,
                              Id il) noexcept {
        return ins.op == op && ins.x == x && ins.y == y && ins.z == z && ins.il_offset == il;
    };

    const Id get_ref_il = ctx.rule->get_ref_offset;
    const Id bge_il = get_ref_il - 5u;
    const Id false_const_il = get_ref_il - 3u;
    const Id false_ret_il = get_ref_il - 2u;
    const Id copy0_il = get_ref_il - 1u;
    const Id arg1_il = get_ref_il + 5u;
    const Id write_il = ctx.rule->write_offset;
    const Id true_const_il = write_il + 5u;
    const Id true_ret_il = write_il + 6u;

    // Block 0: ins[0] Address(arg0 -> slot 2) at IL_0000.
    {
        const auto& s0 = checked.sites[0];
        if (!check_ins(checked.instructions[0], ir::Op::Managed, 0u, 0u, 1u, 0x00u) ||
            s0.op != ir::ManagedOp::Address || s0.il_offset != 0x00u ||
            s0.source != 0u || s0.count != 1u || s0.destination != 2u ||
            !(s0.result == span_ref) || !(s0.binding == ir::ManagedBinding{}) ||
            !no_switch_metadata(s0) || !exact_base_roots(ctx, s0.roots)) {
            return false;
        }
    }

    // Block 0: ins[1] Call Span<byte>::get_Length(slot 2 -> slot 2) at IL_0002.
    {
        const auto& s1 = checked.sites[1];
        if (!check_ins(checked.instructions[1], ir::Op::Managed, 2u, 1u, 1u, 0x02u) ||
            s1.op != ir::ManagedOp::Call || s1.il_offset != 0x02u ||
            s1.source != 2u || s1.count != 1u || s1.destination != 2u ||
            s1.binding.service != 0u || !s1.binding.symbol || !no_switch_metadata(s1)) {
            return false;
        }
        const auto& len_m = table.method(s1.binding.symbol);
        if (len_m.definition.image != ctx.core || len_m.owner != ctx.span_t ||
            (len_m.flags & 0x10u) != 0u || !len_m.arguments.empty() || !len_m.parameters.empty() ||
            !len_m.result || table.type(len_m.result).element != 0x08u) {
            return false;
        }
        const auto len_info = core_image.method(len_m.definition.token);
        if (len_info.owner != ctx.span_def.token || len_info.name != "get_Length") {
            return false;
        }
        ir::ManagedBinding exp_len{};
        exp_len.symbol = s1.binding.symbol;
        exp_len.owner = span_val;
        exp_len.value = {Kind::I32, len_m.result, false};
        const ir::Root slot2{2u, span_ref};
        if (!(s1.binding == exp_len) || !(s1.result == exp_len.value) ||
            !exact_base_roots(ctx, s1.roots, &slot2)) {
            return false;
        }
    }

    // Block 0: ins[2] exact size constant or SizeOf(Half) -> slot 3 at IL_0007.
    if (!ctx.has_size_site) {
        if (!check_ins(checked.instructions[2], ir::Op::ConstI32, 3u, ctx.rule->size_const, 0u,
                       0x07u)) {
            return false;
        }
    } else {
        const auto& s2 = checked.sites[2];
        ir::ManagedBinding exp_sz{};
        exp_sz.symbol = ctx.arg1_t;
        exp_sz.value = {Kind::Value, ctx.arg1_t, false};
        if (!check_ins(checked.instructions[2], ir::Op::Managed, 0u, 2u, 0u, 0x07u) ||
            s2.op != ir::ManagedOp::SizeOf || s2.il_offset != 0x07u ||
            s2.source != 0u || s2.count != 0u || s2.destination != 3u ||
            !(s2.result == ValueType{Kind::I32, 0u, false}) || !(s2.binding == exp_sz) ||
            !no_switch_metadata(s2) || !exact_base_roots(ctx, s2.roots)) {
            return false;
        }
    }

    // Block 0: ins[3] Bge(slot 2, slot 3 -> ins[6]) at bge_il.
    if (!check_ins(checked.instructions[3], ir::Op::Bge, 2u, 3u, 6u, bge_il)) {
        return false;
    }

    const auto check_bool_return = [&](Id ins_idx, Id site_idx, Id il) {
        const auto& s = checked.sites[site_idx];
        ir::ManagedBinding exp_ret{};
        exp_ret.value = bool_val;
        return check_ins(checked.instructions[ins_idx], ir::Op::Managed, 2u, site_idx, 1u, il) &&
               s.op == ir::ManagedOp::Return && s.il_offset == il &&
               s.source == 2u && s.count == 1u && s.destination == 0u &&
               s.result == ValueType{} && s.binding == exp_ret &&
               no_switch_metadata(s) && exact_base_roots(ctx, s.roots);
    };

    // Block 1: ins[4] ConstI32(slot 2 <- 0), ins[5] Return(slot 2).
    const Id ret0_site = ctx.has_size_site ? 3u : 2u;
    if (!check_ins(checked.instructions[4], ir::Op::ConstI32, 2u, 0u, 0u, false_const_il) ||
        !check_bool_return(5u, ret0_site, false_ret_il)) {
        return false;
    }

    // Block 2: ins[6] Copy(arg0 -> slot 2) at copy0_il.
    const Id copy0_site = ret0_site + 1u;
    {
        const auto& s = checked.sites[copy0_site];
        if (!check_ins(checked.instructions[6], ir::Op::Managed, 0u, copy0_site, 1u, copy0_il) ||
            s.op != ir::ManagedOp::Copy || s.il_offset != copy0_il ||
            s.source != 0u || s.count != 1u || s.destination != 2u ||
            !(s.result == span_val) || !(s.binding == ir::ManagedBinding{}) ||
            !no_switch_metadata(s) || !exact_base_roots(ctx, s.roots)) {
            return false;
        }
    }

    // Block 2: ins[7] Call MemoryMarshal::GetReference<byte>(slot 2 -> slot 2) at get_ref_il.
    const Id getref_site = copy0_site + 1u;
    {
        const auto& s = checked.sites[getref_site];
        if (!check_ins(checked.instructions[7], ir::Op::Managed, 2u, getref_site, 1u, get_ref_il) ||
            s.op != ir::ManagedOp::Call || s.il_offset != get_ref_il ||
            s.source != 2u || s.count != 1u || s.destination != 2u ||
            s.binding.service != 0u || !s.binding.symbol || !no_switch_metadata(s)) {
            return false;
        }
        const auto& gr_m = table.method(s.binding.symbol);
        if (gr_m.definition.image != ctx.core || (gr_m.flags & 0x10u) == 0u ||
            gr_m.arguments.size() != 1u || gr_m.arguments.front() != ctx.byte_t ||
            gr_m.parameters.size() != 1u || gr_m.parameters.front() != ctx.span_t) {
            return false;
        }
        const auto gr_info = core_image.method(gr_m.definition.token);
        if (gr_info.owner != ctx.mm_def.token || gr_info.name != "GetReference") {
            return false;
        }
        ir::ManagedBinding exp_gr{};
        exp_gr.symbol = s.binding.symbol;
        exp_gr.value = byte_ref;
        exp_gr.parameters = {span_val};
        const ir::Root slot2{2u, span_val};
        if (!(s.binding == exp_gr) || !(s.result == byte_ref) ||
            !exact_base_roots(ctx, s.roots, &slot2)) {
            return false;
        }
    }

    // Block 2: arg1 load or bool normalization -> slot 3.
    switch (ctx.rule->arg1_mode) {
    case BitConverterArg1Mode::BoolNorm:
        if (!check_ins(checked.instructions[8], ir::Op::ConvU1, 3u, 1u, 0u, 0x12u) ||
            !check_ins(checked.instructions[9], ir::Op::ConstI32, 4u, 0u, 0u, 0x13u) ||
            !check_ins(checked.instructions[10], ir::Op::CgtUn, 3u, 3u, 4u, 0x14u) ||
            !check_ins(checked.instructions[11], ir::Op::ConvU1, 3u, 3u, 0u, 0x16u)) {
            return false;
        }
        break;
    case BitConverterArg1Mode::ConvU2:
        if (!check_ins(checked.instructions[8], ir::Op::ConvU2, 3u, 1u, 0u, arg1_il)) return false;
        break;
    case BitConverterArg1Mode::ConvI2:
        if (!check_ins(checked.instructions[8], ir::Op::ConvI2, 3u, 1u, 0u, arg1_il)) return false;
        break;
    case BitConverterArg1Mode::Move:
        if (!check_ins(checked.instructions[8], ir::Op::Move, 3u, 1u, 0u, arg1_il)) return false;
        break;
    case BitConverterArg1Mode::Move64:
        if (!check_ins(checked.instructions[8], ir::Op::Move64, 3u, 1u, 0u, arg1_il)) return false;
        break;
    case BitConverterArg1Mode::CopyI64:
    case BitConverterArg1Mode::CopyValue: {
        const Id copy1_site = getref_site + 1u;
        const auto& s = checked.sites[copy1_site];
        const ValueType expected_res{ctx.expected_kind, ctx.arg1_t, false};
        const ir::Root slot2{2u, byte_ref};
        if (!check_ins(checked.instructions[8], ir::Op::Managed, 1u, copy1_site, 1u, arg1_il) ||
            s.op != ir::ManagedOp::Copy || s.il_offset != arg1_il ||
            s.source != 1u || s.count != 1u || s.destination != 3u ||
            !(s.result == expected_res) || !(s.binding == ir::ManagedBinding{}) ||
            !no_switch_metadata(s) || !exact_base_roots(ctx, s.roots, &slot2)) {
            return false;
        }
        break;
    }
    }

    // Block 2: Call Service::WriteUnaligned(slot 2, slot 3) at write_il.
    const Id write_ins_idx = ctx.is_bool ? 12u : 9u;
    if (!check_ins(checked.instructions[write_ins_idx], ir::Op::Managed, 2u, ctx.write_site_idx,
                   2u, write_il) ||
        !valid_bitconverter_write_site_single(table, caller, ctx,
                                              checked.sites[ctx.write_site_idx])) {
        return false;
    }

    // Block 2: ConstI32(slot 2 <- 1) and Return(slot 2).
    const Id ret1_site = ctx.write_site_idx + 1u;
    return ret1_site + 1u == site_count &&
           check_ins(checked.instructions[write_ins_idx + 1u], ir::Op::ConstI32, 2u, 1u, 0u,
                     true_const_il) &&
           check_bool_return(write_ins_idx + 2u, ret1_site, true_ret_il);
}

}  // namespace

bool is_bitconverter_write_caller(const types::BindingScope& scope, types::Definition caller) {
    return match_bitconverter_write_rule(scope, caller) != nullptr;
}

std::uint32_t bitconverter_write_offset(const types::BindingScope& scope,
                                        types::Definition caller) {
    const auto* rule = match_bitconverter_write_rule(scope, caller);
    return rule ? rule->write_offset : unknown_offset;
}

bool valid_bitconverter_write_body(const types::InstantiationTable& table, Id caller,
                                   types::Definition caller_definition,
                                   const ir::CheckedMethod& checked) {
    BitConverterWriteContext ctx;
    return resolve_bitconverter_write_context(table, caller, caller_definition, ctx) &&
           valid_bitconverter_write_body_impl(table, caller, ctx, checked);
}

bool valid_bitconverter_write_site(const types::InstantiationTable& table, Id caller,
                                   types::Definition caller_definition,
                                   const ir::ManagedSite& site,
                                   const ir::CheckedMethod* checked) {
    BitConverterWriteContext ctx;
    if (!resolve_bitconverter_write_context(table, caller, caller_definition, ctx) ||
        !valid_bitconverter_write_site_single(table, caller, ctx, site)) {
        return false;
    }
    if (!checked) {
        return true;
    }
    return valid_bitconverter_write_body_impl(table, caller, ctx, *checked) &&
           &site == &checked->sites[ctx.write_site_idx];
}

void validate_math_sincos_binding(types::InstantiationTable& table, types::LayoutTable& layouts,
                                  const ir::ManagedBinding& binding) {
    SinCosShape shape;
    if (!verify_sincos_shape(table, binding, shape)) {
        throw Failure{Error::Unsupported, "Invalid Math/MathF::SinCos service binding"};
    }
    std::uint32_t sin_off = 0;
    std::uint32_t cos_off = 0;
    if (!locate_sincos_fields(table, layouts, shape, sin_off, cos_off)) {
        throw Failure{Error::Unsupported, "Unsupported ValueTuple layout for Math/MathF::SinCos"};
    }
}

bool valid_math_sincos_site(const types::InstantiationTable& table, Id caller,
                            types::Definition caller_definition, const ir::ManagedSite& site) {
    if (!caller || site.op != ir::ManagedOp::Call ||
        site.binding.service != static_cast<Id>(Service::MathSinCos) ||
        !supports_service(Service::MathSinCos) ||
        site.count != 1u || site.source != site.destination ||
        !(site.result == site.binding.value)) {
        return false;
    }
    if (table.method(caller).definition != caller_definition) return false;
    SinCosShape shape;
    if (!verify_sincos_shape(table, site.binding, shape)) return false;
    for (const auto& root : site.roots) {
        if (root.slot == site.source) return false;
    }
    return matches_direct_static_call_site(table, caller, site.il_offset, site.binding.symbol);
}

void execute_math_sincos(const ir::ManagedSite& site, vm::ManagedValues& values,
                         vm::ManagedHeap& heap, types::LayoutTable& layouts) {
    require_site(site.op == ir::ManagedOp::Call &&
                 site.binding.service == static_cast<Id>(Service::MathSinCos) &&
                 supports_service(Service::MathSinCos) &&
                 site.count == 1u && site.source == site.destination &&
                 site.result == site.binding.value &&
                 values.belongs_to(heap.heap()) && &heap.layouts() == &layouts,
                 "Invalid checked MathSinCos service site");
    auto& table = heap.instances();
    SinCosShape shape;
    require_site(verify_sincos_shape(table, site.binding, shape),
                 "Invalid MathSinCos binding shape");
    std::uint32_t sin_off = 0;
    std::uint32_t cos_off = 0;
    require_site(locate_sincos_fields(table, layouts, shape, sin_off, cos_off),
                 "Invalid MathSinCos ValueTuple layout");

    const std::uint64_t raw = values.load_bits(site.source);
    std::uint64_t sin_bits = 0;
    std::uint64_t cos_bits = 0;
    if (shape.single) {
        const auto a = static_cast<std::uint32_t>(raw);
        if (is_nan_f32(a)) {
            sin_bits = a | f32_qnan_bit;
            cos_bits = sin_bits;
        } else {
#if defined(_M_X64) || defined(__x86_64__)
            const floating::FloatingEnvironment environment;
#endif
            const int saved_errno = errno;
            const float x = floating::unpack<float>(a);
            sin_bits = floating::pack(std::sinf(x));
            cos_bits = floating::pack(std::cosf(x));
            errno = saved_errno;
        }
    } else {
        if (is_nan_f64(raw)) {
            sin_bits = raw | f64_qnan_bit;
            cos_bits = sin_bits;
        } else {
#if defined(_M_X64) || defined(__x86_64__)
            const floating::FloatingEnvironment environment;
#endif
            const int saved_errno = errno;
            const double x = floating::unpack<double>(raw);
            sin_bits = floating::pack(std::sin(x));
            cos_bits = floating::pack(std::cos(x));
            errno = saved_errno;
        }
    }
    const auto& ret_layout = layouts.storage(shape.tuple_type);
    values.set_value(site.destination, ret_layout);
    const auto dst = values.local(site.destination, ret_layout);
    dst.slice(sin_off, shape.elem_bytes).store_bits(sin_bits);
    dst.slice(cos_off, shape.elem_bytes).store_bits(cos_bits);
}

void validate_float_to_int_native_binding(types::InstantiationTable& table,
                                          types::LayoutTable& layouts, Id caller,
                                          const ir::ManagedBinding& binding) {
    FloatToIntShape shape;
    if (!verify_float_to_int_shape(table, caller, binding, shape)) {
        throw Failure{Error::Unsupported, "Unsupported ConvertToIntegerNative target or binding"};
    }
    const auto dst_size = layouts.storage(shape.dst_type).size_bytes();
    if (!valid_int_primitive_width(shape.dst_code, dst_size)) {
        throw Failure{Error::Unsupported, "Unsupported ConvertToIntegerNative target width"};
    }
}

bool valid_float_to_int_native_site(const types::InstantiationTable& table, Id caller,
                                    types::Definition caller_definition,
                                    const ir::ManagedSite& site) {
    if (!caller || site.op != ir::ManagedOp::Call ||
        site.binding.service != static_cast<Id>(Service::FloatToIntegerNative) ||
        !supports_service(Service::FloatToIntegerNative) ||
        site.il_offset != float_to_int_native_self_call_offset ||
        site.count != 1u || site.source != site.destination ||
        !(site.result == site.binding.value)) {
        return false;
    }
    if (table.method(caller).definition != caller_definition) return false;
    FloatToIntShape shape;
    if (!verify_float_to_int_shape(table, caller, site.binding, shape)) return false;
    for (const auto& root : site.roots) {
        if (root.slot == site.source) return false;
    }
    return intrinsic_call::call_operand(table, caller, site.il_offset, site.binding.symbol) != 0u;
}

void execute_float_to_int_native(const ir::ManagedSite& site, vm::ManagedValues& values,
                                 vm::ManagedHeap& heap, types::LayoutTable& layouts,
                                 Id caller) {
    require_site(caller != 0u && site.op == ir::ManagedOp::Call &&
                 site.binding.service == static_cast<Id>(Service::FloatToIntegerNative) &&
                 supports_service(Service::FloatToIntegerNative) &&
                 site.il_offset == float_to_int_native_self_call_offset &&
                 site.count == 1u && site.source == site.destination &&
                 site.result == site.binding.value &&
                 values.belongs_to(heap.heap()) && &heap.layouts() == &layouts,
                 "Invalid checked FloatToIntegerNative service site");
    auto& table = heap.instances();
    FloatToIntShape shape;
    require_site(verify_float_to_int_shape(table, caller, site.binding, shape),
                 "Invalid FloatToIntegerNative binding shape");
    const auto dst_size = layouts.storage(shape.dst_type).size_bytes();
    require_site(valid_int_primitive_width(shape.dst_code, dst_size),
                 "Invalid FloatToIntegerNative target width");

    const std::uint64_t raw = values.load_bits(site.source);
    std::uint64_t out = 0;
    {
#if defined(_M_X64) || defined(__x86_64__)
        const floating::FloatingEnvironment environment;
#endif
        const double x = shape.single
            ? static_cast<double>(floating::unpack<float>(static_cast<std::uint32_t>(raw)))
            : floating::unpack<double>(raw);
        out = convert_float_to_int_native_bits(x, shape.dst_code, dst_size);
    }
    values.set_bits(site.destination, out);
}

}  // namespace novaclr::bcl::net10
