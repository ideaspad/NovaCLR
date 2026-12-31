#include "clone_view.h"

#include <algorithm>
#include <cstdint>

namespace novaclr::bcl::net10 {
namespace {
using Index = std::uint32_t;
using ir::Kind;
using ir::ManagedOp;
using types::InstantiationTable;
using types::MethodId;

constexpr Index clone = 0x060006ec;
constexpr Index size_method = 0x06008115;

void require(bool test, Index offset = unknown_offset) {
    if (!test) {
        throw Failure{Error::Unsupported, "Unverified object clone layout projection",
                      unknown_offset, offset};
    }
}

template<std::size_t N>
bool matches(Bytes bytes, const std::uint8_t (&expected)[N]) {
    return bytes.size == N && std::equal(expected, expected + N, bytes.data);
}

// Authenticated win-x64 CoreLib only. The proof covers every call, branch,
// spill and return. The original IL is always the executable input.
bool trusted(const InstantiationTable& table, MethodId caller) {
    const auto& method = table.method(caller);
    const auto def = method.definition;
    const auto& scope = table.scope();
    if ((def.token != clone && def.token != size_method) ||
        scope.core_library() != def.image || !scope.is_framework(def.image) ||
        !method.arguments.empty()) {
        return false;
    }
    const auto& image = scope.image(def.image);
    const auto info = image.method(def.token);
    const auto body = image.body(def.token);
    require(body.local_signature && !body.init_locals && !body.has_eh && body.max_stack == 3);
    const auto& tables = image.tables();
    const auto locals = tables.blob(tables.column(body.local_signature, 0));
    if (def.token == clone) {
        constexpr std::uint8_t signature[] = {0x20, 0, 0x1c};
        constexpr std::uint8_t storage[] = {7, 4, 0x1c, 0x19, 0x10, 5, 0x10, 5};
        constexpr std::uint8_t instructions[] = {
        0x02,0x0a,0x12,0x00,0x28,0x95,0x00,0x00,0x2b,0x28,0x0f,0x81,0x00,0x06,0x06,0x28,
        0x15,0x81,0x00,0x06,0x0b,0x02,0x28,0x14,0x81,0x00,0x06,0x0c,0x06,0x28,0x14,0x81,
        0x00,0x06,0x0d,0x06,0x28,0x1b,0x81,0x00,0x06,0x28,0x43,0x81,0x00,0x06,0x2c,0x0a,
        0x09,0x08,0x07,0x28,0x6c,0x03,0x00,0x06,0x2b,0x08,0x09,0x08,0x07,0x28,0xab,0x1e,
        0x00,0x06,0x06,0x2a
        };
        require(info.owner == scope.find_type(def.image, "System", "Object").token &&
                info.name == "MemberwiseClone" && info.flags == 0x85 && !info.impl_flags &&
                matches(info.signature, signature) && matches(locals, storage) && matches(body.il, instructions));
        // Handle creation is exclusively AsPointer(ref local) -> private
        // handle ctor. RawData is exclusively a representation reinterpret
        // followed by ldflda. Neither is an alternate managed copy routine.
        constexpr std::uint8_t create[] = {2,0x28,0x7d,0x11,0,0x2b,0x73,0xb5,0x83,0,6,0x2a};
        constexpr std::uint8_t data[] = {2,0x28,0x95,0x11,0,0x2b,0x7c,0xf7,0x15,0,4,0x2a};
        require(matches(image.body(0x060083b6).il, create) && matches(image.body(0x06008114).il, data));
        require(classify_service(scope, {def.image, 0x0600810f}, {Service::AllocateClone}) ==
                Service::AllocateClone, 9);
        require(classify_service(scope, {def.image, 0x0600811b}, {Service::ContainsGcPointers, 0x06008143}) ==
                Service::ContainsGcPointers, 0x24);
    } else {
        constexpr std::uint8_t signature[] = {0, 1, 0x19, 0x1c};
        constexpr std::uint8_t storage[] = {7, 2, 0x0f, 0x11, 0x9c, 0x34, 0x19};
        constexpr std::uint8_t instructions[] = {
        0x02,0x28,0x1b,0x81,0x00,0x06,0x0a,0x06,0x7b,0x08,0x16,0x00,0x04,0xe0,0x18,0x20,
        0x08,0x00,0x00,0x00,0x5a,0xd3,0x59,0x0b,0x06,0x28,0x42,0x81,0x00,0x06,0x2c,0x17,
        0x07,0x02,0x28,0x2d,0x00,0x00,0x2b,0x7b,0xf8,0x15,0x00,0x04,0xe0,0x06,0x7b,0x06,
        0x16,0x00,0x04,0xe0,0x5a,0x58,0x0b,0x02,0x28,0xe0,0x05,0x00,0x06,0x07,0x2a
        };
        require(info.owner == scope.find_type(def.image, "System.Runtime.CompilerServices", "RuntimeHelpers").token &&
                info.name == "GetRawObjectDataSize" && info.flags == 0x93 && info.impl_flags == 0x100 &&
                matches(info.signature, signature) && matches(locals, storage) && matches(body.il, instructions));
    }
    return true;
}

struct Edge {
    bool size_query;
    Index offset;
    Index token;
    Service service;
};

constexpr Edge edges[] = {
    {false, 4,    0x2b000095, Service::CloneHandle},
    {false, 9,    0x0600810f, Service::AllocateClone},
    {false, 0x16, 0x06008114, Service::CloneData},
    {false, 0x1d, 0x06008114, Service::CloneData},
    {false, 0x24, 0x0600811b, Service::CloneDescriptor},
    {false, 0x29, 0x06008143, Service::ContainsGcPointers},
    {true,  1,    0x0600811b, Service::CloneDescriptor},
    {true,  8,    0x04001608, Service::CloneBaseSize},
    {true,  0x19, 0x06008142, Service::CloneArray},
    {true,  0x22, 0x2b00002d, Service::CloneDescriptor},
    {true,  0x27, 0x040015f8, Service::CloneLength},
    {true,  0x2e, 0x04001606, Service::CloneStride}
};

bool matches_field(const types::BindingScope& scope, types::Definition member, Service op) {
    switch (op) {
    case Service::CloneBaseSize: return matches_array_projection(scope, member, op);
    case Service::CloneStride: return matches_array_projection(scope, member, Service::ArrayComponentSize);
    case Service::CloneLength: return matches_array_projection(scope, member, Service::ArrayLength);
    default: return false;
    }
}

const Edge* at(bool size_query, Index offset) {
    for (const auto& edge : edges) {
        if (edge.size_query == size_query && edge.offset == offset) return &edge;
    }
    return nullptr;
}

}  // namespace

std::optional<CloneView> prove_clone(InstantiationTable& table, MethodId caller) {
    if (!trusted(table, caller)) return std::nullopt;
    return CloneView{table.method(caller).definition.token == size_method,
        {Kind::Ref, table.primitive(0x1c)}, {Kind::I32, table.primitive(5)},
        {Kind::I32, table.primitive(2)}, {Kind::I32, table.primitive(9)}, {Kind::I32, table.primitive(7)}};
}

std::optional<ir::ManagedBinding> CloneView::binding(InstantiationTable& table, MethodId caller,
        ManagedOp op, Index token, Index offset) const {
    const auto edge = at(size_query, offset);
    if (!edge) return std::nullopt;
    const bool field = (token >> 24) == 4;
    require(edge->token == token && op == (field ? ManagedOp::LoadField : ManagedOp::Call), offset);
    ir::ManagedBinding result;
    result.symbol = field ? table.bind_field(caller, token) : table.bind_method(caller, token);
    result.service = static_cast<Index>(edge->service);
    const ir::ValueType handle{Kind::ByRef, object.type};
    if (field) {
        require(matches_field(table.scope(), table.field(result.symbol).definition, edge->service), offset);
        result.owner = object;
        result.value = edge->service == Service::CloneStride ? u16 : u32;
    } else if (edge->service == Service::CloneHandle || edge->service == Service::AllocateClone) {
        result.parameters = {handle};
        if (edge->service == Service::CloneHandle) result.value = handle;
    } else {
        result.parameters = {object};
        if (edge->service == Service::CloneData) result.value = {Kind::ByRef, byte.type};
        else result.value = edge->service == Service::CloneDescriptor ? object : flag;
    }
    return result;
}

void CloneView::lower(ir::CheckedMethod& code) const {
    for (auto& site : code.sites) {
        const auto edge = at(size_query, site.il_offset);
        if (!edge) continue;
        require(site.binding.service == static_cast<Index>(edge->service) &&
                site.count == 1 && site.result == site.binding.value, site.il_offset);
        if (site.op == ManagedOp::LoadField) {
            // A projected field access consumes the rooted instance. No
            // field offset or native metadata pointer can escape.
            site.op = ManagedOp::Call;
            site.binding.owner = {};
            site.binding.parameters = {object};
        }
    }
}

bool clone_service(Service service) noexcept {
    for (const auto& edge : edges) {
        if (edge.service == service) return true;
    }
    return false;
}

bool clone_site(const InstantiationTable& table, MethodId caller, const ir::ManagedSite& site) {
    const auto& binding = site.binding;
    if (site.op != ManagedOp::Call || !trusted(table, caller) || site.count != 1 ||
        site.source == UINT32_MAX || binding.owner.kind != Kind::Void ||
        binding.parameters.size() != 1 || !(site.result == binding.value) ||
        site.result.readonly_byref || binding.host_callback || binding.constructor ||
        binding.delegate || binding.constrained_type || binding.function ||
        binding.vararg_start != UINT32_MAX || binding.transfer != ir::CallTransfer::Normal ||
        binding.writes_last_argument || binding.writes_receiver) return false;
    const auto def = table.method(caller).definition;
    const auto edge = at(def.token == size_method, site.il_offset);
    if (!edge || binding.service != static_cast<Index>(edge->service)) return false;
    if (site.destination != (edge->service == Service::AllocateClone ? 0u : site.source)) return false;
    const bool handle = edge->service == Service::CloneHandle || edge->service == Service::AllocateClone;
    const auto param = binding.parameters.front();
    if (param.kind != (handle ? Kind::ByRef : Kind::Ref) || param.readonly_byref ||
        !param.type || table.type(param.type).element != 0x1c) return false;
    bool rooted = false;
    for (const auto& root : site.roots) {
        if (root.slot != site.source) continue;
        if (rooted || !(root.value == param)) return false;
        rooted = true;
    }
    if (!rooted) return false;
    const auto target = (edge->token >> 24) == 4 ? table.field(binding.symbol).definition
                                                 : table.method(binding.symbol).definition;
    if (target.image != def.image) return false;
    if ((edge->token >> 24) == 4 && !matches_field(table.scope(), target, edge->service)) return false;
    if (edge->token == 0x2b000095 || edge->token == 0x2b00002d) {
        const auto& args = table.method(binding.symbol).arguments;
        if (args.size() != 1) return false;
        if (edge->token == 0x2b000095) {
            if (target.token != 0x060083b6 || args.front() != param.type) return false;
        } else if (target.token != 0x06008361 || table.type(args.front()).definition !=
                   table.scope().find_type(def.image, "System.Runtime.CompilerServices", "RawArrayData")) {
            return false;
        }
    } else if (target.token != edge->token) {
        return false;
    }
    switch (edge->service) {
    case Service::CloneHandle: return site.result == param;
    case Service::AllocateClone: return site.result.kind == Kind::Void;
    case Service::CloneDescriptor: return site.result == param;
    case Service::CloneData: return site.result.kind == Kind::ByRef && table.type(site.result.type).element == 5;
    case Service::CloneArray:
    case Service::ContainsGcPointers:
        return site.result.kind == Kind::I32 && table.type(site.result.type).element == 2;
    case Service::CloneLength:
    case Service::CloneBaseSize:
        return site.result.kind == Kind::I32 && table.type(site.result.type).element == 9;
    case Service::CloneStride:
        return site.result.kind == Kind::I32 && table.type(site.result.type).element == 7;
    default: return false;
    }
}

}  // namespace novaclr::bcl::net10
