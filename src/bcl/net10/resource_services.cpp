#include "resource_services.h"

#include "metadata/cli_image.h"
#include "metadata/manifest_resource.h"
#include "types/layout_table.h"
#include "vm/managed_access.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/resource_windows.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace novaclr::bcl::net10 {
namespace {

using ir::Kind;
using ir::ManagedBinding;
using ir::ManagedOp;
using ir::ValueType;
using types::BindingScope;
using types::Definition;
using types::FieldId;
using types::InstantiationTable;
using types::LayoutTable;
using types::MethodId;
using types::TypeId;

constexpr std::string_view core_mvid = "1676f84744ccdb4091dba39140060003";

// Exact CoreLib 10.0.14 win-x64 IL & local-signature blobs for all pinned
// embedded manifest resource wrappers and UnmanagedMemoryStream methods.
constexpr std::string_view il_060085e5 =
    "042d0b03727b03007028990c0006032d03142b06036f850a00060a7e870300040b062c0304"
    "2d09060428ef0900062b1806284d190006120173f001000a04284d19000628f30900060c02"
    "086fda8300062a";
constexpr std::string_view locals_060085e5 = "07030e030e";

constexpr std::string_view il_060085e6 =
    "020a120073bd83000603120228e48500060b0716e02e0d0207086e086e1773288600062a142a";
constexpr std::string_view locals_060085e6 = "0703129fa80f0509";

constexpr std::string_view il_060085f6 =
    "140a020b120173bd8300061200286301002b28f5850006062a";
constexpr std::string_view locals_060085f6 = "07021d0e129fa8";

constexpr std::string_view il_060085fa =
    "140a140b020c120273bd830006031200289201002b120173b483000628f98500060d091533"
    "02142a06070973bd8800062a";
constexpr std::string_view locals_060085fa = "0704129fa80e129fa808";

constexpr std::string_view il_0600977e =
    "02167dbe1f00040216e07db81f0004020328179100062a";

constexpr std::string_view il_0600977f =
    "027bbe1f00042d061428862400062a";

constexpr std::string_view il_06009786 =
    "026f059100062d06142886240006027bbc1f00042a";

constexpr std::string_view il_06009787 =
    "0372ad03007028a602002b026f059100062d0614288624000602037dbc1f00042a";

constexpr std::string_view il_0600978a =
    "030405284191000602030405734c15000a288c9700062a";

constexpr std::string_view il_0600978c =
    "02287f970006022880970006027bbc1f00040a027cbb1f000428d94200066e06590f0128b9"
    "00000a6a28760600060b07166a3002162a07690c08162f02162a027bb71f00042c3d16e00d"
    "027bb71f000412036f6e7e00060328a200002b0906d358027bba1f00046ee05808d328ab1e"
    "0006de270916e02e0b027bb71f00046f6f7e0006dc0328a200002b027bb81f000406d35808"
    "d328ab1e0006020607587dbc1f0004082a";

constexpr std::string_view il_0600978f =
    "02287f970006022880970006027bbc1f00040a027cbb1f000428d94200066e0b0607320215"
    "2a0206176a587dbc1f0004027bb71f00042c3216e00d027bb71f000412036f6e7e00060906"
    "d358027bba1f00046ee058470cde1c0916e02e0b027bb71f00046f6f7e0006dc027bb81f00"
    "0406d358470c082a";

constexpr std::string_view locals_0600978c_978f = "07040a0a080f05";

constexpr std::string_view il_06009790 =
    "02287f97000604450300000002000000140000002d0000002b45030a06166a2f4928842200"
    "0673159400067a027bbc1f000403580a06166a2f30288422000673159400067a027bbb1f00"
    "046e03580a06166a2f16288422000673159400067a28cc20000673870c00067a02067dbc1f"
    "0004062a";
constexpr std::string_view locals_06009790 = "07010a";

constexpr ResourceServiceDescriptor descriptors[] = {
    {ResourceService::None, true, true, false, false},
    {ResourceService::OpenManifestResourceStream, true, true, false, false},
    {ResourceService::GetManifestResourceNames, true, true, true, false},
    {ResourceService::GetManifestResourceInfo, true, true, false, false},
    {ResourceService::ManifestStreamReadCore, true, true, false, false},
    {ResourceService::ManifestStreamReadByte, true, true, false, false},
    {ResourceService::ManifestStreamDispose, true, true, false, false},
    {ResourceService::ManifestStreamSetPosition, true, true, false, false},
    {ResourceService::ManifestStreamReadArray, true, true, false, false},
    {ResourceService::ManifestStreamSeek, true, true, false, false},
    {ResourceService::ManifestStreamThrowClosed, true, true, false, false},
    {ResourceService::ThrowIfNullResourceArg, true, true, false, false},
    {ResourceService::ConcatResourceName, true, true, true, false},
};

bool matches_hex(Bytes bytes, std::string_view hex) {
    constexpr char digits[] = "0123456789abcdef";
    if (hex.size() % 2 != 0u || bytes.size != hex.size() / 2) {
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

bool authenticated_corelib(const BindingScope& scope, std::uint32_t image) {
    if (scope.core_library() != image || !scope.is_framework(image)) {
        return false;
    }
    const auto& tables = scope.image(image).tables();
    return matches_hex(tables.guid(tables.column(1, 2)), core_mvid);
}

bool valid_method_token(const metadata::CliImage& image, std::uint32_t token) {
    const auto rid = token & 0x00ffffffu;
    return (token >> 24) == 6u && rid != 0u && rid <= image.tables().rows(6);
}

bool matches_simple_wrapper(const metadata::CliImage& image, std::uint32_t token,
                            std::uint32_t owner_token, std::uint32_t flags,
                            std::string_view name, std::string_view sig,
                            std::uint32_t local_sig_token, std::string_view local_sig_hex,
                            std::string_view il_hex) {
    if (!valid_method_token(image, token)) {
        return false;
    }
    const auto info = image.method(token);
    if (info.owner != owner_token || info.flags != flags || info.impl_flags != 0u ||
        info.name != name || !info.rva || !matches_hex(info.signature, sig)) {
        return false;
    }
    const auto body = image.body(token);
    if (body.has_eh || body.local_signature != local_sig_token || !matches_hex(body.il, il_hex)) {
        return false;
    }
    if (local_sig_token) {
        const auto& tables = image.tables();
        if (!matches_hex(tables.blob(tables.column(local_sig_token, 0)), local_sig_hex)) {
            return false;
        }
    }
    return true;
}

bool matches_ums_eh_wrapper(const metadata::CliImage& image, std::uint32_t token,
                            std::uint32_t flags, std::string_view name, std::string_view sig,
                            std::string_view il_hex,
                            std::uint32_t try_off, std::uint32_t try_len,
                            std::uint32_t handler_off, std::uint32_t handler_len) {
    if (!valid_method_token(image, token)) {
        return false;
    }
    const auto info = image.method(token);
    if (info.owner != 0x0200093eu || info.flags != flags || info.impl_flags != 0u ||
        info.name != name || !info.rva || !matches_hex(info.signature, sig)) {
        return false;
    }
    const auto body = image.body(token);
    if (!body.has_eh || body.clauses.size() != 1u || body.local_signature != 0x11000d22u ||
        !matches_hex(body.il, il_hex)) {
        return false;
    }
    const auto& c = body.clauses[0];
    if (c.flags != 2u || c.try_offset != try_off || c.try_length != try_len ||
        c.handler_offset != handler_off || c.handler_length != handler_len ||
        c.class_token_or_filter_offset != 0u) {
        return false;
    }
    const auto& tables = image.tables();
    return matches_hex(tables.blob(tables.column(body.local_signature, 0)), locals_0600978c_978f);
}

bool matches_wrapper_token(const metadata::CliImage& image, std::uint32_t token) {
    switch (token) {
    case 0x060085e5u:
        return matches_simple_wrapper(image, 0x060085e5u, 0x020007eau, 0x00c6u,
                                      "GetManifestResourceStream", "200212a32812832c0e",
                                      0x11000b1bu, locals_060085e5, il_060085e5);
    case 0x060085e6u:
        return matches_simple_wrapper(image, 0x060085e6u, 0x020007eau, 0x00c6u,
                                      "GetManifestResourceStream", "200112a3280e",
                                      0x11000b1cu, locals_060085e6, il_060085e6);
    case 0x060085f6u:
        return matches_simple_wrapper(image, 0x060085f6u, 0x020007eau, 0x00c6u,
                                      "GetManifestResourceNames", "20001d0e",
                                      0x11000b20u, locals_060085f6, il_060085f6);
    case 0x060085fau:
        return matches_simple_wrapper(image, 0x060085fau, 0x020007eau, 0x00c6u,
                                      "GetManifestResourceInfo", "200112a0f80e",
                                      0x11000b22u, locals_060085fa, il_060085fa);
    case 0x0600977eu:
        return matches_simple_wrapper(image, 0x0600977eu, 0x0200093eu, 0x00c4u,
                                      "Dispose", "20010102", 0u, {}, il_0600977e);
    case 0x0600977fu:
        return matches_simple_wrapper(image, 0x0600977fu, 0x0200093eu, 0x0081u,
                                      "EnsureNotClosed", "200001", 0u, {}, il_0600977f);
    case 0x06009786u:
        return matches_simple_wrapper(image, 0x06009786u, 0x0200093eu, 0x08c6u,
                                      "get_Position", "20000a", 0u, {}, il_06009786);
    case 0x06009787u:
        return matches_simple_wrapper(image, 0x06009787u, 0x0200093eu, 0x08c6u,
                                      "set_Position", "2001010a", 0u, {}, il_06009787);
    case 0x0600978au:
        return matches_simple_wrapper(image, 0x0600978au, 0x0200093eu, 0x00c6u,
                                      "Read", "2003081d050808", 0u, {}, il_0600978a);
    case 0x0600978cu:
        return matches_ums_eh_wrapper(image, 0x0600978cu, 0x0083u,
                                      "ReadCore", "2001081511871c0105", il_0600978c,
                                      0x4au, 0x29u, 0x73u, 0x11u);
    case 0x0600978fu:
        return matches_ums_eh_wrapper(image, 0x0600978fu, 0x00c6u,
                                      "ReadByte", "200008", il_0600978f,
                                      0x3bu, 0x1eu, 0x59u, 0x11u);
    case 0x06009790u:
        return matches_simple_wrapper(image, 0x06009790u, 0x0200093eu, 0x00c6u,
                                      "Seek", "20020a0a11a44c",
                                      0x110000c0u, locals_06009790, il_06009790);
    default:
        return false;
    }
}

void append_call_token(std::vector<std::uint8_t>& code, std::uint32_t token) {
    code.push_back(0x28u);  // call
    code.push_back(static_cast<std::uint8_t>(token & 0xffu));
    code.push_back(static_cast<std::uint8_t>((token >> 8) & 0xffu));
    code.push_back(static_cast<std::uint8_t>((token >> 16) & 0xffu));
    code.push_back(static_cast<std::uint8_t>((token >> 24) & 0xffu));
    code.push_back(0x2au);  // ret
}

bool is_reference_type(const InstantiationTable& table, TypeId id) {
    if (!id) {
        return false;
    }
    const auto& t = table.type(id);
    if (t.open_definition) {
        return false;
    }
    if (t.element == 0x0eu || t.element == 0x1cu || t.element == 0x1du) {
        return true;
    }
    return t.element == 0u && !table.is_value_type(id);
}

bool derives_from(const InstantiationTable& table, TypeId derived, TypeId base) {
    if (!derived || !base) {
        return false;
    }
    if (derived == base) {
        return true;
    }
    const auto& base_info = table.type(base);
    if (base_info.element == 0x1cu) {
        return is_reference_type(table, derived);
    }
    if (!is_reference_type(table, derived) || base_info.element != 0u ||
        !base_info.arguments.empty()) {
        return false;
    }
    const auto& scope = table.scope();
    auto cur = table.type(derived).definition;
    for (unsigned depth = 0; depth < 64u && cur.token; ++depth) {
        if (cur == base_info.definition) {
            return true;
        }
        const auto& tables = scope.image(cur.image).tables();
        const auto coded = tables.column(cur.token, 3);
        if (!coded) {
            return false;
        }
        const auto tag = coded & 3u;
        if (tag == 0u || tag == 1u) {
            cur = scope.type(cur.image, (tag ? 0x01000000u : 0x02000000u) | (coded >> 2));
        } else {
            return false;
        }
    }
    return false;
}

bool clean_resource_binding(const ManagedBinding& b, bool has_owner) {
    if (!b.symbol || (!has_owner && !(b.owner == ValueType{})) ||
        b.constrained_type || b.receiver_type || b.constructor || b.delegate ||
        b.function || b.string_length != UINT32_MAX || b.writes_receiver ||
        b.writes_last_argument || b.numeric != ir::Numeric::None || b.unaligned ||
        b.readonly_element || b.transfer != ir::CallTransfer::Normal ||
        b.vararg_start != UINT32_MAX || b.returns_typed_reference ||
        b.argument_frame || b.nonzero_result || b.host_callback ||
        b.readonly_field || b.readonly_receiver) {
        return false;
    }
    return true;
}

bool valid_resource_roots(const InstantiationTable& table, const ir::ManagedSite& site,
                          bool has_owner) {
    if (site.source > UINT32_MAX - site.count) {
        return false;
    }
    const auto check_slot = [&](std::uint32_t slot, ValueType expected) {
        std::uint32_t matches = 0;
        for (const auto& root : site.roots) {
            if (root.slot != slot) {
                continue;
            }
            ++matches;
            if (expected.kind == Kind::Ref) {
                if (root.value.kind != Kind::Ref || root.value.readonly_byref) {
                    return false;
                }
                if (root.value.type != 0u && !derives_from(table, root.value.type, expected.type)) {
                    return false;
                }
            } else if (expected.kind == Kind::ByRef || expected.kind == Kind::Value) {
                if (!(root.value == expected) || root.value.readonly_byref) {
                    return false;
                }
            } else {
                return false;
            }
        }
        const bool needs_root = expected.kind == Kind::Ref || expected.kind == Kind::ByRef ||
                                expected.kind == Kind::Value;
        return matches == (needs_root ? 1u : 0u);
    };

    std::uint32_t index = 0;
    if (has_owner) {
        if (!check_slot(site.source, site.binding.owner)) {
            return false;
        }
        ++index;
    }
    for (const auto& param : site.binding.parameters) {
        if (!check_slot(site.source + index, param)) {
            return false;
        }
        ++index;
    }
    return index == site.count;
}

bool permitted_site(ResourceService service, std::uint32_t caller_token,
                    std::uint32_t sink_token, std::uint32_t il_offset) {
    struct Entry {
        ResourceService service;
        std::uint32_t caller;
        std::uint32_t sink;
        std::uint32_t offset;
    };
    constexpr Entry entries[] = {
        {ResourceService::OpenManifestResourceStream, 0x060085e6u, 0x060085e6u, 0x02u},
        {ResourceService::GetManifestResourceNames, 0x060085f6u, 0x060085f6u, 0x01u},
        {ResourceService::GetManifestResourceInfo, 0x060085fau, 0x060085fau, 0x02u},
        {ResourceService::ManifestStreamReadCore, 0x0600978cu, 0x0600978cu, 0x02u},
        {ResourceService::ManifestStreamReadByte, 0x0600978fu, 0x0600978fu, 0x01u},
        {ResourceService::ManifestStreamDispose, 0x0600977eu, 0x0600977eu, 0x02u},
        {ResourceService::ManifestStreamSetPosition, 0x06009787u, 0x06009787u, 0x02u},
        {ResourceService::ManifestStreamReadArray, 0x0600978au, 0x0600978au, 0x04u},
        {ResourceService::ManifestStreamSeek, 0x06009790u, 0x06009790u, 0x03u},
        {ResourceService::ManifestStreamThrowClosed, 0x0600977fu, 0x06002486u, 0x09u},
        {ResourceService::ManifestStreamThrowClosed, 0x06009786u, 0x06002486u, 0x09u},
        {ResourceService::ThrowIfNullResourceArg, 0x060085e5u, 0x06000c99u, 0x09u},
        {ResourceService::ConcatResourceName, 0x060085e5u, 0x060009f3u, 0x43u},
    };
    for (const auto& entry : entries) {
        if (entry.service == service && entry.caller == caller_token &&
            entry.sink == sink_token && entry.offset == il_offset) {
            return true;
        }
    }
    return false;
}

FieldId find_field_by_token(InstantiationTable& table, TypeId owner, std::uint32_t token) {
    for (const auto id : table.instance_fields(owner)) {
        if (table.field(id).definition.token == token) {
            return id;
        }
    }
    throw Failure{Error::ResolutionFailed, "Missing expected CoreLib resource field",
                  unknown_offset, unknown_offset, token};
}

FieldId find_field_by_name(InstantiationTable& table, TypeId owner, std::string_view name) {
    const auto& scope = table.scope();
    for (const auto id : table.instance_fields(owner)) {
        const auto def = table.field(id).definition;
        const auto& rows = scope.image(def.image).tables();
        if (rows.string(rows.column(def.token, 1)) == name) {
            return id;
        }
    }
    throw Failure{Error::ResolutionFailed, "Missing expected CoreLib field"};
}

std::vector<std::uint8_t> utf8_to_utf16_le(std::string_view text) {
    std::vector<std::uint8_t> out;
    out.reserve(text.size() * 2u);
    auto push_unit = [&](std::uint32_t u) {
        out.push_back(static_cast<std::uint8_t>(u & 0xffu));
        out.push_back(static_cast<std::uint8_t>((u >> 8) & 0xffu));
    };
    for (std::size_t i = 0; i < text.size();) {
        const auto lead = static_cast<unsigned char>(text[i++]);
        const std::size_t rest = lead < 0x80u ? 0u : lead < 0xe0u ? 1u : lead < 0xf0u ? 2u : 3u;
        if (rest > text.size() - i) {
            throw Failure{Error::BadImage, "Truncated UTF-8 resource name"};
        }
        std::uint32_t cp = rest ? (lead & (0x3fu >> rest)) : lead;
        for (std::size_t j = 0; j < rest; ++j) {
            cp = (cp << 6) | (static_cast<unsigned char>(text[i++]) & 0x3fu);
        }
        if (cp > 0xffffu) {
            cp -= 0x10000u;
            push_unit(0xd800u | (cp >> 10));
            push_unit(0xdc00u | (cp & 0x3ffu));
        } else {
            push_unit(cp);
        }
    }
    return out;
}

gc::ObjectRef allocate_ascii_string(vm::ManagedHeap& heap, TypeId str_type,
                                    std::string_view ascii) {
    std::vector<std::uint8_t> utf16(ascii.size() * 2u, 0u);
    for (std::size_t i = 0; i < ascii.size(); ++i) {
        utf16[2u * i] = static_cast<std::uint8_t>(ascii[i]);
    }
    return heap.allocate_string(str_type, {utf16.data(), static_cast<std::uint32_t>(utf16.size())});
}

void raise_managed_exception(ResourceCallContext& call, const ResourceLayouts& rl,
                             TypeId ex_type, std::uint32_t hresult,
                             std::string_view message = {},
                             gc::ObjectRef param_name_ref = {},
                             bool is_arg_exception = false,
                             std::string_view param_name_literal = {}) {
    auto& heap = call.heap;
    if (call.before_alloc) {
        call.before_alloc(call.alloc_ctx, ex_type, 0u);
    }
    // Allocate message string (if any), optional literal ParamName string, and
    // exception object back-to-back with zero GC stops between them so no
    // unrooted temporary can be swept.
    gc::ObjectRef msg_obj{};
    if (!message.empty()) {
        msg_obj = allocate_ascii_string(heap, rl.string_type, message);
    }
    gc::ObjectRef resolved_param = param_name_ref;
    if (is_arg_exception && !resolved_param.address && !param_name_literal.empty()) {
        resolved_param = allocate_ascii_string(heap, rl.string_type, param_name_literal);
    }
    const auto ex = heap.allocate(ex_type);
    const auto data = vm::ManagedAccess::payload(heap.heap(), ex);
    data.slice(rl.ex_hresult, 4u).store_bits(hresult);
    data.slice(rl.ex_xcode, 4u).store_bits(0xe0434352u);
    if (msg_obj.address) {
        data.slice(rl.ex_message, rl.ref_bytes).store_reference(msg_obj);
    }
    if (is_arg_exception && resolved_param.address) {
        data.slice(rl.arg_ex_param_name, rl.ref_bytes).store_reference(resolved_param);
    }
    call.wrote_heap = true;
    call.thrown_address = ex.address;
    call.thrown_generation = ex.generation;
}

bool derives_from(InstantiationTable& table, TypeId actual, TypeId expected) {
    for (unsigned depth = 0; depth < 64u && actual; ++depth) {
        if (actual == expected) {
            return true;
        }
        actual = table.base_type(actual);
    }
    return false;
}

bool valid_manifest_resource_utf16(const std::uint8_t* raw, std::uint32_t byte_len) noexcept {
    if (!raw || (byte_len & 1u) != 0u) {
        return false;
    }
    const std::uint32_t count = byte_len / 2u;
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::uint16_t u = static_cast<std::uint16_t>(
            raw[2u * i] | (static_cast<std::uint16_t>(raw[2u * i + 1u]) << 8));
        if (u == 0u) {
            return false;
        }
        if (u >= 0xd800u && u <= 0xdbffu) {
            if (i + 1u >= count) {
                return false;
            }
            const std::uint16_t lo = static_cast<std::uint16_t>(
                raw[2u * (i + 1u)] | (static_cast<std::uint16_t>(raw[2u * (i + 1u) + 1u]) << 8));
            if (lo < 0xdc00u || lo > 0xdfffu) {
                return false;
            }
            ++i;
        } else if (u >= 0xdc00u && u <= 0xdfffu) {
            return false;
        }
    }
    return true;
}

void raise_null_reference(ResourceCallContext& call, const ResourceLayouts& rl) {
    raise_managed_exception(call, rl, rl.null_reference_ex, 0x80004003u);
}

bool check_manifest_stream_readable(ResourceCallContext& call, const ResourceLayouts& rl,
                                    gc::ObjectRef stream_obj,
                                    std::optional<vm::ResourceWindow>& win_out,
                                    std::int64_t& pos_out, std::uint64_t& len_out) {
    auto& heap = call.heap;
    if (!derives_from(heap.instances(), heap.type_id(stream_obj), rl.unmanaged_stream)) {
        throw Failure{Error::BadArgument, "Expected UnmanagedMemoryStream receiver"};
    }
    const auto data = vm::ManagedAccess::payload(heap.heap(), stream_obj);
    const auto is_open = data.slice(rl.ums_is_open, 1u).load_bits() != 0u;
    if (!is_open) {
        raise_managed_exception(call, rl, rl.object_disposed_ex, 0x80131622u,
                                "Cannot access a closed Stream.");
        return false;
    }
    const auto access = static_cast<std::uint32_t>(data.slice(rl.ums_access, 4u).load_bits());
    if ((access & 1u) == 0u) {
        raise_managed_exception(call, rl, rl.not_supported_ex, 0x80131515u,
                                "Stream does not support reading.");
        return false;
    }
    const auto safe_buf = data.slice(rl.ums_buffer, rl.ref_bytes).load_reference();
    if (safe_buf.address) {
        throw Failure{Error::Unsupported, "SafeBuffer UnmanagedMemoryStream is unsupported"};
    }
    const auto loaded = heap.resources().load(stream_obj, rl.ums_mem_field);
    if (!loaded.has_value()) {
        throw Failure{Error::Unsupported, "UnmanagedMemoryStream lacks a verified resource window"};
    }
    const auto pos = static_cast<std::int64_t>(data.slice(rl.ums_position, 8u).load_bits());
    const auto len = data.slice(rl.ums_length, rl.nuint_bytes).load_bits();
    if (len > loaded->size_bytes()) {
        throw Failure{Error::StaleHandle, "ManifestResourceStream length exceeds resource window"};
    }
    win_out = *loaded;
    pos_out = pos;
    len_out = len;
    return true;
}

}  // namespace

std::optional<ManagedBinding> ResourceWrapperProof::binding(ManagedOp op, std::uint32_t token,
                                                            std::uint32_t offset) const {
    for (const auto& entry : bindings) {
        if (entry.op == op && entry.token == token && entry.offset == offset) {
            return entry.binding;
        }
    }
    return std::nullopt;
}

const ResourceServiceDescriptor& describe_resource_service(ResourceService service) noexcept {
    const auto index = static_cast<std::size_t>(service);
    if (index >= sizeof(descriptors) / sizeof(descriptors[0])) {
        return descriptors[0];
    }
    return descriptors[index];
}

std::optional<ResourceWrapperProof> prove_resource_wrapper(InstantiationTable& table,
                                                           MethodId caller) {
    if (!caller) {
        return std::nullopt;
    }
    const auto& method = table.method(caller);
    const auto def = method.definition;
    const auto& scope = table.scope();
    if (!method.arguments.empty() || table.type(method.owner).open_definition ||
        !authenticated_corelib(scope, def.image)) {
        return std::nullopt;
    }
    const auto& image = scope.image(def.image);
    if (!matches_wrapper_token(image, def.token)) {
        return std::nullopt;
    }

    const auto obj_id = table.primitive(0x1cu);
    const auto str_id = table.primitive(0x0eu);
    const auto char_id = table.primitive(0x03u);
    const auto bool_id = table.primitive(0x02u);
    const auto i32_id = table.primitive(0x08u);
    const auto i64_id = table.primitive(0x0au);

    const ValueType obj_v{Kind::Ref, obj_id};
    const ValueType str_v{Kind::Ref, str_id};
    const ValueType char_v{Kind::I32, char_id};
    const ValueType bool_v{Kind::I32, bool_id};
    const ValueType i32_v{Kind::I32, i32_id};
    const ValueType i64_v{Kind::I64, i64_id};

    // Whole-body minimal projections for the 9 resource & UnmanagedMemoryStream
    // methods that touch raw pointers, QCallAssembly handles, or cold SR paths.
    auto make_whole_body = [&](ResourceService svc, std::uint32_t arg_count,
                               std::vector<ValueType> params, ValueType result,
                               bool strip_eh, std::uint32_t min_stack) -> ResourceWrapperProof {
        ResourceWrapperProof proof;
        proof.replace_locals = true;
        proof.strip_regions = strip_eh;
        proof.min_max_stack = min_stack;
        for (std::uint32_t i = 0; i < arg_count; ++i) {
            proof.code.push_back(static_cast<std::uint8_t>(0x02u + i));  // ldarg.0..3
        }
        const auto call_offset = static_cast<std::uint32_t>(proof.code.size());
        append_call_token(proof.code, def.token);
        ManagedBinding b{};
        b.symbol = caller;
        b.service = resource_service_tag(svc);
        b.owner = {Kind::Ref, method.owner};
        b.parameters = std::move(params);
        b.value = result;
        proof.bindings.push_back({ManagedOp::Call, call_offset, def.token, std::move(b)});
        return proof;
    };

    switch (def.token) {
    case 0x060085e6u:
        return make_whole_body(ResourceService::OpenManifestResourceStream, 2u,
                               {str_v}, {Kind::Ref, method.result}, false, 2u);
    case 0x060085f6u:
        return make_whole_body(ResourceService::GetManifestResourceNames, 1u,
                               {}, {Kind::Ref, method.result}, false, 1u);
    case 0x060085fau:
        return make_whole_body(ResourceService::GetManifestResourceInfo, 2u,
                               {str_v}, {Kind::Ref, method.result}, false, 2u);
    case 0x0600978cu:
        return make_whole_body(ResourceService::ManifestStreamReadCore, 2u,
                               {{Kind::Value, method.parameters.at(0)}}, i32_v, true, 2u);
    case 0x0600978fu:
        return make_whole_body(ResourceService::ManifestStreamReadByte, 1u,
                               {}, i32_v, true, 1u);
    case 0x0600977eu:
        return make_whole_body(ResourceService::ManifestStreamDispose, 2u,
                               {bool_v}, ValueType{}, false, 2u);
    case 0x06009787u:
        return make_whole_body(ResourceService::ManifestStreamSetPosition, 2u,
                               {i64_v}, ValueType{}, false, 2u);
    case 0x0600978au:
        return make_whole_body(ResourceService::ManifestStreamReadArray, 4u,
                               {{Kind::Ref, method.parameters.at(0)}, i32_v, i32_v},
                               i32_v, false, 4u);
    case 0x06009790u:
        return make_whole_body(ResourceService::ManifestStreamSeek, 3u,
                               {i64_v, {Kind::I32, method.parameters.at(1)}},
                               i64_v, false, 3u);
    case 0x0600977fu:
    case 0x06009786u: {
        // Keep EnsureNotClosed (0600977F) and get_Position (06009786) running
        // 100% original IL; project only the cold IL_0009 StreamClosed throw.
        const auto body = image.body(def.token);
        ResourceWrapperProof proof;
        proof.code.assign(body.il.data, body.il.data + body.il.size);
        ManagedBinding b{};
        b.symbol = table.bind_method(caller, 0x06002486u);
        b.service = resource_service_tag(ResourceService::ManifestStreamThrowClosed);
        b.parameters = {str_v};
        proof.bindings.push_back({ManagedOp::Call, 0x09u, 0x06002486u, std::move(b)});
        return proof;
    }
    case 0x060085e5u: {
        // Keep RuntimeAssembly::GetManifestResourceStream(Type, string) running
        // original Type::get_Namespace, Type::Delimiter, String::Concat(s,s),
        // and callvirt Assembly::GetManifestResourceStream(string) IL; project
        // only IL_0009 (ThrowIfNull) and IL_0030..0043 (ns + '.' + name).
        const auto body = image.body(def.token);
        ResourceWrapperProof proof;
        proof.code.assign(body.il.data, body.il.data + body.il.size);
        proof.code[0x30u] = 0x06u;  // ldloc.0 (ns)
        proof.code[0x31u] = 0x07u;  // ldloc.1 ('.')
        proof.code[0x32u] = 0x04u;  // ldarg.2 (name)
        for (std::uint32_t i = 0x33u; i <= 0x42u; ++i) {
            proof.code[i] = 0x00u;  // nop
        }
        {
            ManagedBinding b{};
            b.symbol = table.bind_method(caller, 0x06000c99u);
            b.service = resource_service_tag(ResourceService::ThrowIfNullResourceArg);
            b.parameters = {obj_v, str_v};
            proof.bindings.push_back({ManagedOp::Call, 0x09u, 0x06000c99u, std::move(b)});
        }
        {
            ManagedBinding b{};
            b.symbol = table.bind_method(caller, 0x060009f3u);
            b.service = resource_service_tag(ResourceService::ConcatResourceName);
            b.parameters = {str_v, char_v, str_v};
            b.value = str_v;
            proof.bindings.push_back({ManagedOp::Call, 0x43u, 0x060009f3u, std::move(b)});
        }
        return proof;
    }
    default:
        return std::nullopt;
    }
}

bool valid_resource_service_site(const InstantiationTable& table, MethodId caller,
                                 const ir::ManagedSite& site) {
    const auto service = resource_service_from_tag(site.binding.service);
    if (service == ResourceService::None || !caller || !site.binding.symbol) {
        return false;
    }
    const auto& desc = describe_resource_service(service);
    if (desc.default_authorized) {
        return false;
    }
    const auto& scope = table.scope();
    const auto& caller_info = table.method(caller);
    const auto& sink_info = table.method(site.binding.symbol);
    const auto source = caller_info.definition;
    const auto sink = sink_info.definition;
    if (!authenticated_corelib(scope, source.image) || source.image != sink.image ||
        table.type(caller_info.owner).open_definition ||
        table.type(sink_info.owner).open_definition ||
        !caller_info.arguments.empty() || !sink_info.arguments.empty() ||
        !table.type(caller_info.owner).arguments.empty() ||
        !table.type(sink_info.owner).arguments.empty() ||
        site.op != ManagedOp::Call) {
        return false;
    }
    if (!permitted_site(service, source.token, sink.token, site.il_offset)) {
        return false;
    }
    const auto& image = scope.image(source.image);
    if (!matches_wrapper_token(image, source.token)) {
        return false;
    }
    const auto& b = site.binding;
    if (!(site.result == b.value)) {
        return false;
    }
    const bool is_void = b.value.kind == Kind::Void;
    if (site.destination != (is_void ? 0u : site.source)) {
        return false;
    }
    const bool has_owner =
        service != ResourceService::ManifestStreamThrowClosed &&
        service != ResourceService::ThrowIfNullResourceArg &&
        service != ResourceService::ConcatResourceName;
    if (!clean_resource_binding(b, has_owner)) {
        return false;
    }
    const std::uint32_t expected_count =
        static_cast<std::uint32_t>(b.parameters.size()) + (has_owner ? 1u : 0u);
    if (site.count != expected_count || !valid_resource_roots(table, site, has_owner)) {
        return false;
    }

    const auto is_obj = [&](ValueType v) {
        return v.kind == Kind::Ref && v.type && !v.readonly_byref &&
               table.type(v.type).element == 0x1cu;
    };
    const auto is_str = [&](ValueType v) {
        return v.kind == Kind::Ref && v.type && !v.readonly_byref &&
               table.type(v.type).element == 0x0eu;
    };
    const auto is_char = [&](ValueType v) {
        return v.kind == Kind::I32 && v.type && !v.readonly_byref &&
               table.type(v.type).element == 0x03u;
    };
    const auto is_bool = [&](ValueType v) {
        return v.kind == Kind::I32 && v.type && !v.readonly_byref &&
               table.type(v.type).element == 0x02u;
    };
    const auto is_i32 = [&](ValueType v) {
        return v.kind == Kind::I32 && v.type && !v.readonly_byref &&
               table.type(v.type).element == 0x08u;
    };
    const auto is_i64 = [&](ValueType v) {
        return v.kind == Kind::I64 && v.type && !v.readonly_byref &&
               table.type(v.type).element == 0x0au;
    };
    const auto is_void_v = [](ValueType v) {
        return v == ValueType{};
    };
    const auto is_core_def_ref = [&](ValueType v, std::uint32_t expected_td) {
        if (v.kind != Kind::Ref || !v.type || v.readonly_byref || !is_reference_type(table, v.type)) {
            return false;
        }
        const auto& t = table.type(v.type);
        return t.element == 0u && t.arguments.empty() &&
               t.definition == Definition{source.image, expected_td};
    };
    const auto is_core_enum_i32 = [&](ValueType v, std::uint32_t expected_td) {
        if (v.kind != Kind::I32 || !v.type || v.readonly_byref) {
            return false;
        }
        const auto& t = table.type(v.type);
        return t.element == 0u && t.arguments.empty() &&
               t.definition == Definition{source.image, expected_td};
    };
    const auto is_szarray_of_elem = [&](ValueType v, std::uint8_t elem) {
        if (v.kind != Kind::Ref || !v.type || v.readonly_byref) {
            return false;
        }
        const auto& t = table.type(v.type);
        return t.element == 0x1du && t.arguments.size() == 1u &&
               table.type(t.arguments.front()).element == elem;
    };
    const auto is_span_byte = [&](ValueType v) {
        if (v.kind != Kind::Value || !v.type || v.readonly_byref) {
            return false;
        }
        const auto& t = table.type(v.type);
        return t.element == 0u && t.arguments.size() == 1u &&
               t.definition == Definition{source.image, 0x020001c7u} &&
               table.type(t.arguments.front()).element == 0x05u;
    };

    switch (service) {
    case ResourceService::OpenManifestResourceStream:
        return is_core_def_ref(b.owner, 0x020007eau) && b.parameters.size() == 1u &&
               is_str(b.parameters[0]) && is_core_def_ref(b.value, 0x020008cau);
    case ResourceService::GetManifestResourceNames:
        return is_core_def_ref(b.owner, 0x020007eau) && b.parameters.empty() &&
               is_szarray_of_elem(b.value, 0x0eu);
    case ResourceService::GetManifestResourceInfo:
        return is_core_def_ref(b.owner, 0x020007eau) && b.parameters.size() == 1u &&
               is_str(b.parameters[0]) && is_core_def_ref(b.value, 0x0200083eu);
    case ResourceService::ManifestStreamReadCore:
        return is_core_def_ref(b.owner, 0x0200093eu) && b.parameters.size() == 1u &&
               is_span_byte(b.parameters[0]) && is_i32(b.value);
    case ResourceService::ManifestStreamReadByte:
        return is_core_def_ref(b.owner, 0x0200093eu) && b.parameters.empty() && is_i32(b.value);
    case ResourceService::ManifestStreamDispose:
        return is_core_def_ref(b.owner, 0x0200093eu) && b.parameters.size() == 1u &&
               is_bool(b.parameters[0]) && is_void_v(b.value);
    case ResourceService::ManifestStreamSetPosition:
        return is_core_def_ref(b.owner, 0x0200093eu) && b.parameters.size() == 1u &&
               is_i64(b.parameters[0]) && is_void_v(b.value);
    case ResourceService::ManifestStreamReadArray:
        return is_core_def_ref(b.owner, 0x0200093eu) && b.parameters.size() == 3u &&
               is_szarray_of_elem(b.parameters[0], 0x05u) &&
               is_i32(b.parameters[1]) && is_i32(b.parameters[2]) && is_i32(b.value);
    case ResourceService::ManifestStreamSeek:
        return is_core_def_ref(b.owner, 0x0200093eu) && b.parameters.size() == 2u &&
               is_i64(b.parameters[0]) && is_core_enum_i32(b.parameters[1], 0x02000913u) &&
               is_i64(b.value);
    case ResourceService::ManifestStreamThrowClosed:
        return b.parameters.size() == 1u && is_str(b.parameters[0]) && is_void_v(b.value);
    case ResourceService::ThrowIfNullResourceArg:
        return b.parameters.size() == 2u && is_obj(b.parameters[0]) &&
               is_str(b.parameters[1]) && is_void_v(b.value);
    case ResourceService::ConcatResourceName:
        return b.parameters.size() == 3u && is_str(b.parameters[0]) &&
               is_char(b.parameters[1]) && is_str(b.parameters[2]) && is_str(b.value);
    default:
        return false;
    }
}

TypeId resource_service_allocation_type(InstantiationTable& table, std::uint32_t service_tag) {
    const auto service = resource_service_from_tag(service_tag);
    if (service == ResourceService::None) {
        return 0u;
    }
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || !authenticated_corelib(scope, *core)) {
        return 0u;
    }
    const auto mod = table.module_type(*core);
    switch (service) {
    case ResourceService::OpenManifestResourceStream:
        return table.bind_type_in(mod, 0x020007ebu);
    case ResourceService::GetManifestResourceNames:
        return table.szarray(table.primitive(0x0eu));
    case ResourceService::GetManifestResourceInfo:
        return table.bind_type_in(mod, 0x0200083eu);
    case ResourceService::ConcatResourceName:
        return table.primitive(0x0eu);
    default:
        return 0u;
    }
}

std::vector<TypeId> resource_service_exception_types(InstantiationTable& table,
                                                     std::uint32_t service_tag) {
    const auto service = resource_service_from_tag(service_tag);
    if (service == ResourceService::None) {
        return {};
    }
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || !authenticated_corelib(scope, *core)) {
        return {};
    }
    const auto mod = table.module_type(*core);
    const auto nre = [&] { return table.core_type("NullReferenceException"); };
    const auto arg_null = [&] { return table.bind_type_in(mod, 0x020000f6u); };
    const auto arg_ex = [&] { return table.bind_type_in(mod, 0x020000f5u); };
    const auto arg_oor = [&] { return table.bind_type_in(mod, 0x020000f7u); };
    const auto obj_disp = [&] { return table.bind_type_in(mod, 0x020001a9u); };
    const auto io_ex = [&] { return table.bind_type_in(mod, 0x020008fcu); };
    const auto not_sup = [&] { return table.bind_type_in(mod, 0x02000198u); };

    switch (service) {
    case ResourceService::OpenManifestResourceStream:
    case ResourceService::GetManifestResourceInfo:
        return {nre(), arg_null(), arg_ex()};
    case ResourceService::GetManifestResourceNames:
    case ResourceService::ManifestStreamDispose:
    case ResourceService::ConcatResourceName:
        return {nre()};
    case ResourceService::ManifestStreamReadCore:
    case ResourceService::ManifestStreamReadByte:
        return {nre(), obj_disp(), not_sup()};
    case ResourceService::ManifestStreamSetPosition:
        return {nre(), arg_oor(), obj_disp()};
    case ResourceService::ManifestStreamReadArray:
        return {nre(), arg_null(), arg_oor(), obj_disp(), not_sup()};
    case ResourceService::ManifestStreamSeek:
        return {nre(), obj_disp(), arg_ex(), io_ex()};
    case ResourceService::ManifestStreamThrowClosed:
        return {obj_disp()};
    case ResourceService::ThrowIfNullResourceArg:
        return {arg_null()};
    default:
        return {};
    }
}

ResourceLayouts verify_resource_layouts(InstantiationTable& table, LayoutTable& layouts) {
    if (!layouts.belongs_to(table)) {
        throw Failure{Error::BadArgument, "LayoutTable belongs to another InstantiationTable"};
    }
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || !authenticated_corelib(scope, *core)) {
        throw Failure{Error::Unsupported, "Resource layouts require authenticated CoreLib 10.0.14"};
    }
    const auto mod = table.module_type(*core);
    ResourceLayouts out{};

    out.runtime_assembly = table.bind_type_in(mod, 0x020007eau);
    out.manifest_stream = table.bind_type_in(mod, 0x020007ebu);
    out.unmanaged_stream = table.bind_type_in(mod, 0x0200093eu);
    out.manifest_info = table.bind_type_in(mod, 0x0200083eu);
    out.string_type = table.primitive(0x0eu);
    out.string_array = table.szarray(out.string_type);
    out.byte_array = table.szarray(table.primitive(0x05u));

    const auto span_anchor = table.entry({*core, 0x060085e6u});
    const auto span_open = table.bind_type_token(span_anchor, 0x020001c7u);
    out.span_byte = table.construct_unary(span_open, table.primitive(0x05u));

    out.argument_null_ex = table.bind_type_in(mod, 0x020000f6u);
    out.argument_ex = table.bind_type_in(mod, 0x020000f5u);
    out.argument_out_of_range_ex = table.bind_type_in(mod, 0x020000f7u);
    out.object_disposed_ex = table.bind_type_in(mod, 0x020001a9u);
    out.io_ex = table.bind_type_in(mod, 0x020008fcu);
    out.not_supported_ex = table.bind_type_in(mod, 0x02000198u);
    out.null_reference_ex = table.core_type("NullReferenceException");

    // Validate all non-finalizable closed object layouts up front.
    (void)layouts.object_data(out.runtime_assembly);
    (void)layouts.object_data(out.manifest_stream);
    (void)layouts.object_data(out.unmanaged_stream);
    (void)layouts.object_data(out.manifest_info);
    (void)layouts.object_data(out.argument_null_ex);
    (void)layouts.object_data(out.argument_ex);
    (void)layouts.object_data(out.argument_out_of_range_ex);
    (void)layouts.object_data(out.object_disposed_ex);
    (void)layouts.object_data(out.io_ex);
    (void)layouts.object_data(out.not_supported_ex);
    (void)layouts.object_data(out.null_reference_ex);
    (void)layouts.stack(out.span_byte);

    out.ref_bytes = layouts.storage(table.primitive(0x1cu)).size_bytes();
    out.nuint_bytes = layouts.storage(table.primitive(0x19u)).size_bytes();

    out.ums_mem_field = find_field_by_token(table, out.unmanaged_stream, 0x04001fb8u);
    (void)layouts.resource_offset(out.ums_mem_field);

    out.mrs_manifest_assembly =
        layouts.field_offset(find_field_by_token(table, out.manifest_stream, 0x040017c2u));
    out.ums_buffer =
        layouts.field_offset(find_field_by_token(table, out.unmanaged_stream, 0x04001fb7u));
    out.ums_capacity =
        layouts.field_offset(find_field_by_token(table, out.unmanaged_stream, 0x04001fb9u));
    out.ums_offset =
        layouts.field_offset(find_field_by_token(table, out.unmanaged_stream, 0x04001fbau));
    out.ums_length =
        layouts.field_offset(find_field_by_token(table, out.unmanaged_stream, 0x04001fbbu));
    out.ums_position =
        layouts.field_offset(find_field_by_token(table, out.unmanaged_stream, 0x04001fbcu));
    out.ums_access =
        layouts.field_offset(find_field_by_token(table, out.unmanaged_stream, 0x04001fbdu));
    out.ums_is_open =
        layouts.field_offset(find_field_by_token(table, out.unmanaged_stream, 0x04001fbeu));

    out.mri_ref_assembly =
        layouts.field_offset(find_field_by_token(table, out.manifest_info, 0x0400190du));
    out.mri_file_name =
        layouts.field_offset(find_field_by_token(table, out.manifest_info, 0x0400190eu));
    out.mri_location =
        layouts.field_offset(find_field_by_token(table, out.manifest_info, 0x0400190fu));

    out.span_ref_offset = layouts.field_offset(find_field_by_name(table, out.span_byte, "_reference"));
    out.span_len_offset = layouts.field_offset(find_field_by_name(table, out.span_byte, "_length"));

    const auto ex_type = table.bind_type_in(mod, 0x02000093u);
    out.ex_hresult = layouts.field_offset(find_field_by_name(table, ex_type, "_HResult"));
    out.ex_xcode = layouts.field_offset(find_field_by_name(table, ex_type, "_xcode"));
    out.ex_message = layouts.field_offset(find_field_by_name(table, ex_type, "_message"));
    out.arg_ex_param_name =
        layouts.field_offset(find_field_by_name(table, out.argument_ex, "_paramName"));

    return out;
}

void execute_resource_service(ResourceCallContext& call) {
    const auto service = resource_service_from_tag(call.site.binding.service);
    if (service == ResourceService::None) {
        throw Failure{Error::Unsupported, "Invalid resource service tag"};
    }
    auto& heap = call.heap;
    auto& table = heap.instances();
    auto& values = call.values;
    const auto rl = verify_resource_layouts(table, call.layouts);
    const auto first = call.site.source;
    const auto dst = call.site.destination;

    switch (service) {
    case ResourceService::OpenManifestResourceStream: {
        const auto asm_obj = values.reference(first);
        if (!asm_obj.address) {
            raise_null_reference(call, rl);
            return;
        }
        const auto image = heap.assembly_image(asm_obj);
        const auto name_obj = values.reference(first + 1u);
        if (!name_obj.address) {
            raise_managed_exception(call, rl, rl.argument_null_ex, 0x80004003u,
                                    "Value cannot be null.", {}, true);
            return;
        }
        const auto units = vm::ManagedAccess::string_units(heap.heap(), name_obj);
        if (units.size_bytes() == 0u) {
            raise_managed_exception(call, rl, rl.argument_ex, 0x80070057u,
                                    "String cannot have zero length.", {}, true);
            return;
        }
        const auto* raw = heap.heap().data(name_obj).data + units.offset_bytes();
        // ECMA-335 #Strings entries are strictly NUL-free valid UTF-8; a UTF-16
        // query containing embedded NUL or an unpaired surrogate can never match
        // an embedded resource and returns null cleanly per .NET 10.0.14.
        if (!valid_manifest_resource_utf16(raw, units.size_bytes())) {
            values.set_reference(dst, {});
            return;
        }
        const auto found = metadata::ManifestResource::find_utf16(
            table.scope().image(image), {raw, units.size_bytes()});
        if (!found.has_value()) {
            values.set_reference(dst, {});
            return;
        }
        const auto window = heap.resources().open(image, *found);
        const auto length = window.size_bytes();
        if (call.before_alloc) {
            call.before_alloc(call.alloc_ctx, rl.manifest_stream, 0u);
        }
        const auto live_asm = values.reference(first);
        const auto stream = heap.allocate(rl.manifest_stream);
        const auto data = vm::ManagedAccess::payload(heap.heap(), stream);
        data.slice(rl.mrs_manifest_assembly, rl.ref_bytes).store_reference(live_asm);
        data.slice(rl.ums_buffer, rl.ref_bytes).store_reference({});
        data.slice(rl.ums_offset, rl.nuint_bytes).store_bits(0u);
        data.slice(rl.ums_length, rl.nuint_bytes).store_bits(length);
        data.slice(rl.ums_capacity, rl.nuint_bytes).store_bits(length);
        data.slice(rl.ums_position, 8u).store_bits(0u);
        data.slice(rl.ums_access, 4u).store_bits(1u);  // FileAccess.Read
        data.slice(rl.ums_is_open, 1u).store_bits(1u);
        heap.resources().store(stream, rl.ums_mem_field, window);
        call.wrote_heap = true;
        values.set_reference(dst, stream);
        return;
    }

    case ResourceService::GetManifestResourceNames: {
        const auto asm_obj = values.reference(first);
        if (!asm_obj.address) {
            raise_null_reference(call, rl);
            return;
        }
        const auto image = heap.assembly_image(asm_obj);
        const auto names = metadata::ManifestResource::list_names(table.scope().image(image));
        if (names.size() > static_cast<std::size_t>(INT32_MAX)) {
            throw Failure{Error::LimitExceeded, "Manifest resource count overflow"};
        }
        const auto count = static_cast<std::uint32_t>(names.size());
        if (call.before_alloc) {
            call.before_alloc(call.alloc_ctx, rl.string_array, count);
        }
        const auto array = heap.allocate(rl.string_array, count);
        // Publish array into the result slot immediately so GC stress sees both
        // the array and all previously populated elements on every string alloc.
        values.set_reference(dst, array);
        call.wrote_heap = true;
        for (std::uint32_t i = 0; i < count; ++i) {
            const auto utf16 = utf8_to_utf16_le(names[i]);
            const auto chars = static_cast<std::uint32_t>(utf16.size() / 2u);
            if (call.before_alloc) {
                call.before_alloc(call.alloc_ctx, rl.string_type, chars);
            }
            const auto str = heap.allocate_string(
                rl.string_type, {utf16.data(), static_cast<std::uint32_t>(utf16.size())});
            vm::ManagedAccess::elements(heap.heap(), array, i, 1u).store_reference(str);
        }
        return;
    }

    case ResourceService::GetManifestResourceInfo: {
        const auto asm_obj = values.reference(first);
        if (!asm_obj.address) {
            raise_null_reference(call, rl);
            return;
        }
        const auto image = heap.assembly_image(asm_obj);
        const auto name_obj = values.reference(first + 1u);
        if (!name_obj.address) {
            raise_managed_exception(call, rl, rl.argument_null_ex, 0x80004003u,
                                    "Value cannot be null.", {}, true);
            return;
        }
        const auto units = vm::ManagedAccess::string_units(heap.heap(), name_obj);
        if (units.size_bytes() == 0u) {
            raise_managed_exception(call, rl, rl.argument_ex, 0x80070057u,
                                    "String cannot have zero length.", {}, true);
            return;
        }
        const auto* raw = heap.heap().data(name_obj).data + units.offset_bytes();
        if (!valid_manifest_resource_utf16(raw, units.size_bytes())) {
            values.set_reference(dst, {});
            return;
        }
        const auto found = metadata::ManifestResource::find_utf16(
            table.scope().image(image), {raw, units.size_bytes()});
        if (!found.has_value()) {
            values.set_reference(dst, {});
            return;
        }
        if (call.before_alloc) {
            call.before_alloc(call.alloc_ctx, rl.manifest_info, 0u);
        }
        const auto info = heap.allocate(rl.manifest_info);
        const auto data = vm::ManagedAccess::payload(heap.heap(), info);
        data.slice(rl.mri_ref_assembly, rl.ref_bytes).store_reference({});
        data.slice(rl.mri_file_name, rl.ref_bytes).store_reference({});
        // ResourceLocation.Embedded (1) | ResourceLocation.ContainedInManifestFile (4) == 5
        data.slice(rl.mri_location, 4u).store_bits(5u);
        call.wrote_heap = true;
        values.set_reference(dst, info);
        return;
    }

    case ResourceService::ManifestStreamReadCore: {
        const auto stream_obj = values.reference(first);
        if (!stream_obj.address) {
            raise_null_reference(call, rl);
            return;
        }
        std::optional<vm::ResourceWindow> win;
        std::int64_t pos = 0;
        std::uint64_t len = 0;
        if (!check_manifest_stream_readable(call, rl, stream_obj, win, pos, len)) {
            return;
        }
        const auto span_ref =
            values.borrow(first + 1u, rl.span_ref_offset, rl.ref_bytes).load_address_or_null();
        const auto span_len = static_cast<std::int32_t>(
            values.borrow(first + 1u, rl.span_len_offset, 4u).load_bits());
        if (span_len < 0) {
            throw Failure{Error::BadImage, "Negative Span<byte> length"};
        }
        const std::uint64_t avail =
            (pos < 0 || static_cast<std::uint64_t>(pos) >= len)
                ? 0u : (len - static_cast<std::uint64_t>(pos));
        const auto to_copy = static_cast<std::uint32_t>(
            std::min<std::uint64_t>(avail, static_cast<std::uint32_t>(span_len)));
        if (to_copy > 0u) {
            if (span_ref.only_zero() || span_ref.staged_zero_window()) {
                throw Failure{Error::Unsupported, "Invalid Span<byte> destination"};
            }
            if (span_ref.is_null() || span_ref.size_bytes() < to_copy) {
                throw Failure{Error::BadArgument, "Invalid Span<byte> destination"};
            }
            if (!span_ref.belongs_to(heap.heap())) {
                throw Failure{Error::StaleHandle,
                              "resource copy destination belongs to another heap"};
            }
            // Preflight the entire [0, to_copy) slice before chunk 0 so mid-copy
            // overlap or permission faults never leave partial writes behind.
            const auto full = span_ref.slice(0u, to_copy);
            full.check_block_permission(true);
            if (full.contains_reference() || full.contains_function()) {
                throw Failure{Error::Unsupported,
                              "resource copy destination overlaps reference or function pointer"};
            }
            if (static_cast<std::uint64_t>(pos) > win->size_bytes() ||
                to_copy > win->size_bytes() - static_cast<std::uint64_t>(pos) ||
                static_cast<std::uint64_t>(pos) > UINT32_MAX - to_copy) {
                throw Failure{Error::BadArgument, "ManifestResourceStream read out of range"};
            }
            const std::uint64_t chunks =
                (static_cast<std::uint64_t>(to_copy) + vm::ManagedAccess::max_batch_bytes - 1u) /
                vm::ManagedAccess::max_batch_bytes;
            if (call.charge_steps) {
                call.charge_steps(call.step_ctx, chunks);
            }
            call.wrote_heap = true;
            std::uint32_t copied = 0u;
            while (copied < to_copy) {
                const auto chunk = std::min<std::uint32_t>(
                    to_copy - copied, vm::ManagedAccess::max_batch_bytes);
                heap.resources().copy_to_address(
                    *win, static_cast<std::uint32_t>(pos) + copied,
                    full.slice(copied, chunk), chunk);
                copied += chunk;
            }
            const auto new_pos = static_cast<std::uint64_t>(pos) + to_copy;
            vm::ManagedAccess::payload(heap.heap(), stream_obj)
                .slice(rl.ums_position, 8u).store_bits(new_pos);
        }
        values.set_bits(dst, to_copy);
        return;
    }

    case ResourceService::ManifestStreamReadByte: {
        const auto stream_obj = values.reference(first);
        if (!stream_obj.address) {
            raise_null_reference(call, rl);
            return;
        }
        std::optional<vm::ResourceWindow> win;
        std::int64_t pos = 0;
        std::uint64_t len = 0;
        if (!check_manifest_stream_readable(call, rl, stream_obj, win, pos, len)) {
            return;
        }
        if (pos < 0 || static_cast<std::uint64_t>(pos) >= len) {
            values.set_bits(dst, static_cast<std::uint64_t>(static_cast<std::uint32_t>(-1)));
            return;
        }
        const auto byte_val =
            heap.resources().read_unsigned(*win, static_cast<std::uint64_t>(pos), 1u) & 0xffu;
        const auto new_pos = static_cast<std::uint64_t>(pos) + 1u;
        call.wrote_heap = true;
        vm::ManagedAccess::payload(heap.heap(), stream_obj)
            .slice(rl.ums_position, 8u).store_bits(new_pos);
        values.set_bits(dst, byte_val);
        return;
    }

    case ResourceService::ManifestStreamDispose: {
        const auto stream_obj = values.reference(first);
        if (!stream_obj.address) {
            raise_null_reference(call, rl);
            return;
        }
        if (!derives_from(table, heap.type_id(stream_obj), rl.unmanaged_stream)) {
            throw Failure{Error::BadArgument, "Expected UnmanagedMemoryStream receiver"};
        }
        const auto data = vm::ManagedAccess::payload(heap.heap(), stream_obj);
        const auto safe_buf = data.slice(rl.ums_buffer, rl.ref_bytes).load_reference();
        if (safe_buf.address) {
            throw Failure{Error::Unsupported, "SafeBuffer UnmanagedMemoryStream is unsupported"};
        }
        if (heap.type_id(stream_obj) == rl.manifest_stream) {
            // Clear the resource window BEFORE mutating _isOpen so post-revoke
            // calls throw StaleHandle with zero heap mutation and wrote_heap == false.
            heap.resources().clear(stream_obj, rl.ums_mem_field);
        }
        call.wrote_heap = true;
        data.slice(rl.ums_is_open, 1u).store_bits(0u);
        return;
    }

    case ResourceService::ManifestStreamSetPosition: {
        const auto stream_obj = values.reference(first);
        if (!stream_obj.address) {
            raise_null_reference(call, rl);
            return;
        }
        if (!derives_from(table, heap.type_id(stream_obj), rl.unmanaged_stream)) {
            throw Failure{Error::BadArgument, "Expected UnmanagedMemoryStream receiver"};
        }
        const auto value = static_cast<std::int64_t>(values.load_bits(first + 1u));
        // Exact .NET 10.0.14 order: negative check runs BEFORE closed check.
        if (value < 0) {
            raise_managed_exception(call, rl, rl.argument_out_of_range_ex, 0x80131502u,
                                    "Non-negative number required.", {}, true, "value");
            return;
        }
        const auto data = vm::ManagedAccess::payload(heap.heap(), stream_obj);
        if (data.slice(rl.ums_is_open, 1u).load_bits() == 0u) {
            raise_managed_exception(call, rl, rl.object_disposed_ex, 0x80131622u,
                                    "Cannot access a closed Stream.");
            return;
        }
        if (data.slice(rl.ums_buffer, rl.ref_bytes).load_reference().address) {
            throw Failure{Error::Unsupported, "SafeBuffer UnmanagedMemoryStream is unsupported"};
        }
        const auto loaded = heap.resources().load(stream_obj, rl.ums_mem_field);
        if (!loaded.has_value()) {
            throw Failure{Error::Unsupported, "UnmanagedMemoryStream lacks a verified resource window"};
        }
        call.wrote_heap = true;
        data.slice(rl.ums_position, 8u).store_bits(static_cast<std::uint64_t>(value));
        return;
    }

    case ResourceService::ManifestStreamReadArray: {
        const auto stream_obj = values.reference(first);
        if (!stream_obj.address) {
            raise_null_reference(call, rl);
            return;
        }
        if (!derives_from(table, heap.type_id(stream_obj), rl.unmanaged_stream)) {
            throw Failure{Error::BadArgument, "Expected UnmanagedMemoryStream receiver"};
        }
        // Exact .NET 10.0.14 Stream::ValidateBufferArguments order runs BEFORE
        // EnsureNotClosed / EnsureReadable!
        const auto buffer_obj = values.reference(first + 1u);
        if (!buffer_obj.address) {
            raise_managed_exception(call, rl, rl.argument_null_ex, 0x80004003u,
                                    "Value cannot be null.", {}, true, "buffer");
            return;
        }
        if (heap.type_id(buffer_obj) != rl.byte_array) {
            throw Failure{Error::Unsupported, "resource copy requires a byte array"};
        }
        const auto offset = static_cast<std::int32_t>(values.load_bits(first + 2u));
        if (offset < 0) {
            raise_managed_exception(call, rl, rl.argument_out_of_range_ex, 0x80131502u,
                                    "Non-negative number required.", {}, true, "offset");
            return;
        }
        const auto count = static_cast<std::int32_t>(values.load_bits(first + 3u));
        const auto buf_len = heap.heap().length(buffer_obj);
        if (count < 0 ||
            static_cast<std::uint64_t>(offset) > static_cast<std::uint64_t>(buf_len) ||
            static_cast<std::uint64_t>(count) >
                static_cast<std::uint64_t>(buf_len) - static_cast<std::uint64_t>(offset)) {
            raise_managed_exception(call, rl, rl.argument_out_of_range_ex, 0x80131502u,
                                    "Offset and length were out of bounds for the array.", {}, true, "count");
            return;
        }
        std::optional<vm::ResourceWindow> win;
        std::int64_t pos = 0;
        std::uint64_t len = 0;
        if (!check_manifest_stream_readable(call, rl, stream_obj, win, pos, len)) {
            return;
        }
        const std::uint64_t avail =
            (pos < 0 || static_cast<std::uint64_t>(pos) >= len)
                ? 0u : (len - static_cast<std::uint64_t>(pos));
        const auto to_copy = static_cast<std::uint32_t>(
            std::min<std::uint64_t>(avail, static_cast<std::uint32_t>(count)));
        if (to_copy > 0u) {
            if (static_cast<std::uint64_t>(pos) > win->size_bytes() ||
                to_copy > win->size_bytes() - static_cast<std::uint64_t>(pos)) {
                throw Failure{Error::BadArgument, "ManifestResourceStream read out of range"};
            }
            const std::uint64_t chunks =
                (static_cast<std::uint64_t>(to_copy) + vm::ManagedAccess::max_batch_bytes - 1u) /
                vm::ManagedAccess::max_batch_bytes;
            if (call.charge_steps) {
                call.charge_steps(call.step_ctx, chunks);
            }
            call.wrote_heap = true;
            std::uint32_t copied = 0u;
            while (copied < to_copy) {
                const auto chunk = std::min<std::uint32_t>(
                    to_copy - copied, vm::ManagedAccess::max_batch_bytes);
                heap.resources().copy_to(
                    *win, static_cast<std::uint64_t>(pos) + copied, buffer_obj,
                    static_cast<std::uint64_t>(offset) + copied, chunk);
                copied += chunk;
            }
            const auto new_pos = static_cast<std::uint64_t>(pos) + to_copy;
            vm::ManagedAccess::payload(heap.heap(), stream_obj)
                .slice(rl.ums_position, 8u).store_bits(new_pos);
        }
        values.set_bits(dst, to_copy);
        return;
    }

    case ResourceService::ManifestStreamSeek: {
        const auto stream_obj = values.reference(first);
        if (!stream_obj.address) {
            raise_null_reference(call, rl);
            return;
        }
        if (!derives_from(table, heap.type_id(stream_obj), rl.unmanaged_stream)) {
            throw Failure{Error::BadArgument, "Expected UnmanagedMemoryStream receiver"};
        }
        const auto data = vm::ManagedAccess::payload(heap.heap(), stream_obj);
        if (data.slice(rl.ums_is_open, 1u).load_bits() == 0u) {
            raise_managed_exception(call, rl, rl.object_disposed_ex, 0x80131622u,
                                    "Cannot access a closed Stream.");
            return;
        }
        if (data.slice(rl.ums_buffer, rl.ref_bytes).load_reference().address) {
            throw Failure{Error::Unsupported, "SafeBuffer UnmanagedMemoryStream is unsupported"};
        }
        const auto loaded = heap.resources().load(stream_obj, rl.ums_mem_field);
        if (!loaded.has_value()) {
            throw Failure{Error::Unsupported, "UnmanagedMemoryStream lacks a verified resource window"};
        }
        const auto offset = static_cast<std::int64_t>(values.load_bits(first + 1u));
        const auto origin = static_cast<std::int32_t>(values.load_bits(first + 2u));
        const auto cur_pos = data.slice(rl.ums_position, 8u).load_bits();
        const auto len = data.slice(rl.ums_length, rl.nuint_bytes).load_bits();
        if (len > loaded->size_bytes()) {
            throw Failure{Error::StaleHandle, "ManifestResourceStream length exceeds resource window"};
        }
        std::int64_t target = 0;
        switch (origin) {
        case 0:  // SeekOrigin.Begin
            target = offset;
            break;
        case 1:  // SeekOrigin.Current
            target = static_cast<std::int64_t>(cur_pos + static_cast<std::uint64_t>(offset));
            break;
        case 2:  // SeekOrigin.End
            target = static_cast<std::int64_t>(len + static_cast<std::uint64_t>(offset));
            break;
        default:
            raise_managed_exception(call, rl, rl.argument_ex, 0x80070057u,
                                    "Invalid seek origin.", {}, true);
            return;
        }
        if (target < 0) {
            raise_managed_exception(call, rl, rl.io_ex, 0x80131620u,
                                    "An attempt was made to move the position before the beginning of the stream.");
            return;
        }
        data.slice(rl.ums_position, 8u).store_bits(static_cast<std::uint64_t>(target));
        call.wrote_heap = true;
        values.set_bits(dst, static_cast<std::uint64_t>(target));
        return;
    }

    case ResourceService::ManifestStreamThrowClosed:
        raise_managed_exception(call, rl, rl.object_disposed_ex, 0x80131622u,
                                "Cannot access a closed Stream.");
        return;

    case ResourceService::ThrowIfNullResourceArg: {
        const auto arg = values.reference(first);
        if (!arg.address) {
            const auto param_name = values.reference(first + 1u);
            raise_managed_exception(call, rl, rl.argument_null_ex, 0x80004003u,
                                    "Value cannot be null.", param_name, true);
        }
        return;
    }

    case ResourceService::ConcatResourceName: {
        const auto ns_obj = values.reference(first);
        const auto delim = static_cast<std::uint16_t>(values.load_bits(first + 1u) & 0xffffu);
        const auto name_obj = values.reference(first + 2u);
        if (!ns_obj.address || !name_obj.address) {
            raise_null_reference(call, rl);
            return;
        }
        const auto ns_units = vm::ManagedAccess::string_units(heap.heap(), ns_obj);
        const auto name_units = vm::ManagedAccess::string_units(heap.heap(), name_obj);
        const std::uint64_t total_bytes =
            static_cast<std::uint64_t>(ns_units.size_bytes()) + 2u +
            static_cast<std::uint64_t>(name_units.size_bytes());
        if (total_bytes > static_cast<std::uint64_t>(INT32_MAX)) {
            throw Failure{Error::LimitExceeded, "Resource name exceeds maximum length"};
        }
        std::vector<std::uint8_t> combined(static_cast<std::size_t>(total_bytes));
        if (ns_units.size_bytes()) {
            std::memcpy(combined.data(),
                        heap.heap().data(ns_obj).data + ns_units.offset_bytes(),
                        ns_units.size_bytes());
        }
        combined[ns_units.size_bytes()] = static_cast<std::uint8_t>(delim & 0xffu);
        combined[ns_units.size_bytes() + 1u] = static_cast<std::uint8_t>((delim >> 8) & 0xffu);
        if (name_units.size_bytes()) {
            std::memcpy(combined.data() + ns_units.size_bytes() + 2u,
                        heap.heap().data(name_obj).data + name_units.offset_bytes(),
                        name_units.size_bytes());
        }
        const auto total_chars = static_cast<std::uint32_t>(total_bytes / 2u);
        if (call.before_alloc) {
            call.before_alloc(call.alloc_ctx, rl.string_type, total_chars);
        }
        const auto joined = heap.allocate_string(
            rl.string_type, {combined.data(), static_cast<std::uint32_t>(combined.size())});
        call.wrote_heap = true;
        values.set_reference(dst, joined);
        return;
    }

    default:
        throw Failure{Error::Unsupported, "Unsupported resource service"};
    }
}

}  // namespace novaclr::bcl::net10
