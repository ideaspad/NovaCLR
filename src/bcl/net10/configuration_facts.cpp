#include "configuration_facts.h"

#include <cstring>

namespace novaclr::bcl::net10 {
namespace {

bool pinned_core(const types::BindingScope& scope, std::uint32_t image) {
    if (scope.core_library() != image || !scope.is_framework(image)) {
        return false;
    }
    // The loader has already authenticated the complete implementation.
    // Select the specific win-x64 10.0.14 metadata used by these rules.
    constexpr std::uint8_t expected[] = {
        0x16, 0x76, 0xf8, 0x47, 0x44, 0xcc, 0xdb, 0x40,
        0x91, 0xdb, 0xa3, 0x91, 0x40, 0x06, 0x00, 0x03
    };
    const auto& rows = scope.image(image).tables();
    const auto id = rows.guid(rows.column(1, 2));
    return id.size == sizeof(expected) && std::memcmp(id.data, expected, sizeof(expected)) == 0;
}

}  // namespace

bool configuration_null(types::InstantiationTable& table, types::FieldId field) {
    const auto& member = table.field(field);
    const auto def = member.definition;
    const auto& scope = table.scope();
    if (member.flags != 0x11 || !pinned_core(scope, def.image)) {
        return false;
    }
    const auto& rows = scope.image(def.image).tables();
    const auto name = rows.string(rows.column(def.token, 1));
    if (name != "s_dataStore" && name != "s_switches") {
        return false;
    }
    // Dictionary<string, object> and Dictionary<string, bool>. No feature
    // value is inferred from a name. Each permitted read still executes.
    constexpr std::uint8_t prefix[] = {0x06, 0x15, 0x12, 0xaa, 0xb8, 0x02, 0x0e};
    const auto signature = rows.blob(rows.column(def.token, 2));
    const auto& owner = table.type(member.owner);
    return owner.definition == scope.find_type(def.image, "System", "AppContext") &&
           owner.arguments.empty() && signature.size == sizeof(prefix) + 1 &&
           std::memcmp(signature.data, prefix, sizeof(prefix)) == 0 &&
           signature.data[sizeof(prefix)] == (name == "s_switches" ? 0x02 : 0x1c) &&
           !table.initializer(member.owner);
}

void validate_feature_probe(types::InstantiationTable& table, types::MethodId method) {
    const auto& target = table.method(method);
    const auto def = target.definition;
    const auto& scope = table.scope();
    if (scope.core_library() != def.image) {
        return;
    }
    const auto& owner = table.type(target.owner);
    const auto& rows = scope.image(def.image).tables();
    if (!owner.definition.token || rows.string(rows.column(owner.definition.token, 1)) != "RuntimeFeature" ||
        owner.definition != scope.find_type(def.image, "System.Runtime.CompilerServices", "RuntimeFeature")) {
        return;
    }
    // Includes .cctor, both getters and IsSupported. A positive answer
    // from any route needs compatible capabilities and initialization
    // evidence. Do not replace managed configuration with a host constant.
    throw Failure{Error::Unsupported, "Runtime feature probe lacks a compatible configuration",
                  rows.file_offset(def.token), unknown_offset, def.token};
}

}  // namespace novaclr::bcl::net10
