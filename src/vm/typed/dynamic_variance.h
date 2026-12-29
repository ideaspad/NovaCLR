#ifndef NOVACLR_VM_TYPED_DYNAMIC_VARIANCE_H
#define NOVACLR_VM_TYPED_DYNAMIC_VARIANCE_H

#include "bcl/net10/corelib.h"
#include "metadata/generic_constraints.h"
#include "metadata/type_spec.h"
#include "vm/typed/array_identity.h"
#include "vm/typed/plan.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <vector>

namespace novaclr::vm::typed::dynamic_variance {

enum class BclFamily : uint8_t {
    None = 0,
    IEnumerable = 1,
    IReadOnlyCollection = 2,
    IReadOnlyList = 3,
    ICollection = 4,
    IList = 5,
    IComparer = 6,
};

struct BclContract {
    BclFamily family = BclFamily::None;
    uint8_t element_tag = 0;
    uint32_t element_token = 0;
};

inline bool is_reference_tag(uint8_t tag) {
    return tag == 0x1cu || tag == 0x0eu || tag == 0x12u;
}

inline bool is_supported_value_tag(uint8_t tag) {
    return tag >= 0x02u && tag <= 0x0du;
}

inline BclFamily bcl_family(const metadata::Tables& tables, const std::vector<uint8_t>& bytes, uint32_t token) {
    if ((token >> 24) != 1u) return BclFamily::None;
    const uint32_t rid = token & 0xffffffu;
    constexpr const char* ns = "System.Collections.Generic";
    if (bcl::net10::is_runtime_ref(tables, rid, bytes, ns, "IEnumerable`1")) return BclFamily::IEnumerable;
    if (bcl::net10::is_runtime_ref(tables, rid, bytes, ns, "IReadOnlyCollection`1"))
        return BclFamily::IReadOnlyCollection;
    if (bcl::net10::is_runtime_ref(tables, rid, bytes, ns, "IReadOnlyList`1")) return BclFamily::IReadOnlyList;
    if (bcl::net10::is_runtime_ref(tables, rid, bytes, ns, "ICollection`1")) return BclFamily::ICollection;
    if (bcl::net10::is_runtime_ref(tables, rid, bytes, ns, "IList`1")) return BclFamily::IList;
    if (bcl::net10::is_runtime_ref(tables, rid, bytes, ns, "IComparer`1")) return BclFamily::IComparer;
    return BclFamily::None;
}

inline bool class_assignable(const std::map<uint32_t, Class>& classes, uint32_t target, uint32_t source) {
    if (!target || !source) return false;
    for (size_t depth = 0; depth < 64 && source; ++depth) {
        if (source == target) return true;
        const auto found = classes.find(source);
        if (found == classes.end()) return false;
        const auto& ifaces = found->second.interfaces;
        if (std::binary_search(ifaces.begin(), ifaces.end(), target)) return true;
        source = found->second.base;
    }
    return false;
}

inline bool ref_element_assignable(const std::map<uint32_t, Class>& classes,
                                   uint8_t target_tag, uint32_t target_token,
                                   uint8_t source_tag, uint32_t source_token) {
    // ECMA-335: value types never participate in reference variance.
    if (!is_reference_tag(target_tag) || !is_reference_tag(source_tag)) return false;
    if (target_tag == 0x1cu) return true;
    if (target_tag == 0x0eu) return source_tag == 0x0eu;
    return source_tag == 0x12u && class_assignable(classes, target_token, source_token);
}

inline BclContract decode_bcl_contract(const metadata::PeView& pe, const metadata::Tables& tables,
                                       const std::vector<uint8_t>& bytes,
                                       const std::map<uint32_t, Class>& classes, uint32_t spec) {
    if ((spec >> 24) != 27u) return {};
    const uint32_t rid = spec & 0xffffffu;
    if (!rid || rid > tables.count(27)) return {};
    const auto blob = tables.blob(tables.get(27, rid, 0));
    if (blob.size < 4 || blob.size > 67 || bytes[blob.offset] != 0x15u || bytes[blob.offset + 1] != 0x12u)
        return {};
    metadata::TypeNode parsed;
    try {
        parsed = metadata::read_type_spec(pe, tables, spec).type;
    } catch (const metadata::ParseError& error) {
        if (error.status == 7) throw;
        return {};
    }
    if (parsed.kind != metadata::ElementType::GenericInst || parsed.children.size() != 2 ||
        parsed.children[0].kind != metadata::ElementType::Class)
        return {};
    const auto family = bcl_family(tables, bytes, parsed.children[0].type_token);
    if (family == BclFamily::None) return {};
    const auto& arg = parsed.children[1];
    const auto tag = static_cast<uint8_t>(arg.kind);
    if (tag == 0x1cu || tag == 0x0eu || is_supported_value_tag(tag)) return {family, tag, 0};
    if (tag == 0x12u) {
        const auto found = classes.find(arg.type_token);
        if (found == classes.end()) return {};
        const auto& info = found->second;
        if (info.generic || info.value_type || info.delegate || (!info.instance_supported && !info.is_interface))
            return {};
        return {family, 0x12u, arg.type_token};
    }
    return {};
}

inline bool is_bcl_contract(const Module& module, uint32_t spec) {
    return decode_bcl_contract(module.pe, module.tables, module.image.bytes, module.classes, spec).family !=
           BclFamily::None;
}

inline bool bcl_contract_assignable(const std::map<uint32_t, Class>& classes,
                                    BclContract target, BclContract source) {
    if (target.family == BclFamily::None || source.family == BclFamily::None) return false;
    int variance = 0;
    bool family_ok = false;
    switch (target.family) {
    case BclFamily::IEnumerable:
        family_ok = source.family == BclFamily::IEnumerable ||
                    source.family == BclFamily::IReadOnlyCollection ||
                    source.family == BclFamily::IReadOnlyList ||
                    source.family == BclFamily::ICollection ||
                    source.family == BclFamily::IList;
        variance = 1;
        break;
    case BclFamily::IReadOnlyCollection:
        family_ok = source.family == BclFamily::IReadOnlyCollection ||
                    source.family == BclFamily::IReadOnlyList;
        variance = 1;
        break;
    case BclFamily::IReadOnlyList:
        family_ok = source.family == BclFamily::IReadOnlyList;
        variance = 1;
        break;
    case BclFamily::ICollection:
        family_ok = source.family == BclFamily::ICollection || source.family == BclFamily::IList;
        variance = 0;
        break;
    case BclFamily::IList:
        family_ok = source.family == BclFamily::IList;
        variance = 0;
        break;
    case BclFamily::IComparer:
        family_ok = source.family == BclFamily::IComparer;
        variance = -1;
        break;
    default:
        return false;
    }
    if (!family_ok) return false;
    if (target.element_tag == source.element_tag && target.element_token == source.element_token) return true;
    if (variance == 1) {
        return ref_element_assignable(classes, target.element_tag, target.element_token,
                                      source.element_tag, source.element_token);
    }
    if (variance == -1) {
        return ref_element_assignable(classes, source.element_tag, source.element_token,
                                      target.element_tag, target.element_token);
    }
    return false;
}

inline bool array_implements_bcl(const metadata::PeView& pe, const metadata::Tables& tables,
                                 const std::vector<uint8_t>& bytes,
                                 const std::map<uint32_t, Class>& classes,
                                 uint32_t target_spec, uint8_t elem_tag, uint32_t elem_token) {
    const auto contract = decode_bcl_contract(pe, tables, bytes, classes, target_spec);
    if (contract.family == BclFamily::None || contract.family == BclFamily::IComparer) return false;
    // ECMA-335: 1D SZARRAY implements IList<U>/ICollection<U>/IEnumerable<U>/IReadOnlyList<U>/IReadOnlyCollection<U>
    // covariantly for reference element types, and only for the exact element type for value types.
    if (is_reference_tag(elem_tag)) {
        return ref_element_assignable(classes, contract.element_tag, contract.element_token, elem_tag, elem_token);
    }
    return contract.element_tag == elem_tag && contract.element_token == 0;
}

inline bool array_type_implements(const Module& module, uint32_t target_spec, Type actual) {
    if ((target_spec >> 24) != 27u || !module.classes.count(target_spec)) return false;
    uint8_t elem_tag = 0;
    uint32_t elem_token = 0;
    if (actual.kind == Kind::ObjectArray) {
        if (!actual.token) {
            elem_tag = 0x1cu;
        } else if (const auto elem = reference_element(actual.token)) {
            elem_tag = 0x12u;
            elem_token = elem;
        } else {
            return false;
        }
    } else if (actual == Type{Kind::StringArray}) {
        elem_tag = 0x0eu;
    } else if (!actual.token) {
        const auto* info = array_identity(static_cast<uint32_t>(actual.kind));
        if (!info) return false;
        elem_tag = info->element;
    } else {
        return false;
    }
    return array_implements_bcl(module.pe, module.tables, module.image.bytes, module.classes,
                                target_spec, elem_tag, elem_token);
}

inline bool array_handle_implements(const Plan& plan, uint32_t target_spec, uint32_t array_handle,
                                    const Module* cached = nullptr) {
    if (!plan.image || (target_spec >> 24) != 27u || !plan.classes.count(target_spec)) return false;
    if (variable_rank(array_handle) || reference_matrix_rank(array_handle) ||
        struct_array_rank(array_handle) || closed_rank(array_handle) > 1)
        return false;
    uint8_t elem_tag = 0;
    uint32_t elem_token = 0;
    if (const auto elem = named_vector_element(array_handle)) {
        elem_tag = 0x12u;
        elem_token = elem;
    } else if (array_handle == static_cast<uint32_t>(Kind::ObjectArray)) {
        elem_tag = 0x1cu;
    } else if (array_handle == static_cast<uint32_t>(Kind::StringArray)) {
        elem_tag = 0x0eu;
    } else if (const auto* info = array_identity(array_handle)) {
        elem_tag = info->element;
    } else {
        return false;
    }
    if (cached && &cached->image == plan.image) {
        return array_implements_bcl(cached->pe, cached->tables, plan.image->bytes, plan.classes,
                                    target_spec, elem_tag, elem_token);
    }
    const metadata::PeView pe(plan.image->bytes);
    const metadata::Tables tables(pe);
    return array_implements_bcl(pe, tables, plan.image->bytes, plan.classes, target_spec, elem_tag, elem_token);
}

inline bool local_generic_arg_supported(const Module& module, const metadata::TypeNode& arg) {
    const auto tag = static_cast<uint8_t>(arg.kind);
    if (tag == 0x1cu || tag == 0x0eu || is_supported_value_tag(tag)) return true;
    if (tag != 0x12u) return false;
    const auto found = module.classes.find(arg.type_token);
    if (found == module.classes.end()) return false;
    const auto& info = found->second;
    return !info.generic && !info.value_type && !info.delegate && (info.instance_supported || info.is_interface);
}

inline metadata::generic_detail::LinkedModules default_local_links(const Module& module) {
    const auto lookup = [&module](const metadata::PeView& pe, const metadata::Tables& tables,
                                  uint32_t token, size_t offset) -> metadata::generic_detail::GenericDefinition {
        if (!tables.belongs_to(pe) || &tables != &module.tables || (token >> 24) != 2u)
            throw metadata::ParseError{5, offset, "missing local generic interface dependency"};
        return {module.pe, module.tables, token & 0xffffffu};
    };
    return {module.pe, module.tables, lookup, {}};
}

inline void check_fault(const Module& module, uint32_t spec,
                        const metadata::generic_detail::LinkedModules* imported_links = nullptr) {
    if ((spec >> 24) != 27u || module.classes.count(spec)) return;
    const uint32_t rid = spec & 0xffffffu;
    if (!rid || rid > module.tables.count(27)) return;
    const auto blob = module.tables.blob(module.tables.get(27, rid, 0));
    if (blob.size < 4 || module.image.bytes[blob.offset] != 0x15u || module.image.bytes[blob.offset + 1] != 0x12u)
        return;
    metadata::TypeNode parsed;
    try {
        parsed = metadata::read_type_spec(module.pe, module.tables, spec).type;
    } catch (const metadata::ParseError& error) {
        if (error.status == 7) throw;
        return;
    }
    if (parsed.kind != metadata::ElementType::GenericInst || parsed.children.size() < 2 ||
        parsed.children[0].kind != metadata::ElementType::Class)
        return;
    const uint32_t head = parsed.children[0].type_token;
    if ((head >> 24) != 2u || !module.classes.count(head)) return;
    const auto& def = module.classes.at(head);
    if (!def.generic) return;
    const auto fallback = default_local_links(module);
    const auto& active = imported_links ? *imported_links : fallback;
    if (def.is_interface) {
        try {
            (void)metadata::generic_detail::match_interface(module.pe, module.tables, parsed, active, parsed);
        } catch (const metadata::ParseError& error) {
            if (error.status == 3 || error.status == 7) throw;
        }
    } else {
        // Validate ordinary generic class variance/constraint metadata on cast/typeof so
        // tampered variance flags on non-interface classes are rejected with status=3.
        std::vector<metadata::TypeNode> args(parsed.children.begin() + 1, parsed.children.end());
        try {
            metadata::validate_generic_constraints(module.pe, module.tables, head, args);
        } catch (const metadata::ParseError& error) {
            if (error.status == 3 || error.status == 7) throw;
        }
    }
}

inline bool index(Module& module, const metadata::generic_detail::LinkedModules* imported_links = nullptr) {
    const uint32_t count = module.tables.count(27);
    if (!count || count > 65536u) return false;

    std::map<uint32_t, BclContract> bcl_specs;
    std::map<uint32_t, metadata::TypeNode> local_specs;
    const auto fallback = default_local_links(module);
    const auto& active_links = imported_links ? *imported_links : fallback;

    for (uint32_t row = 1; row <= count; ++row) {
        const uint32_t token = 0x1b000000u | row;
        if (module.classes.count(token)) continue;
        const auto bcl = decode_bcl_contract(module.pe, module.tables, module.image.bytes, module.classes, token);
        if (bcl.family != BclFamily::None) {
            if (bcl_specs.size() >= 256) throw metadata::ParseError{7, 0, "dynamic interface limit"};
            bcl_specs.emplace(token, bcl);
            continue;
        }
        const auto blob = module.tables.blob(module.tables.get(27, row, 0));
        if (blob.size < 4 || blob.size > 67 ||
            module.image.bytes[blob.offset] != 0x15u || module.image.bytes[blob.offset + 1] != 0x12u)
            continue;
        try {
            auto parsed = metadata::read_type_spec(module.pe, module.tables, token).type;
            if (parsed.kind != metadata::ElementType::GenericInst || parsed.children.size() < 2 ||
                parsed.children.size() > 9 || parsed.children[0].kind != metadata::ElementType::Class)
                continue;
            const uint32_t head = parsed.children[0].type_token;
            if ((head >> 24) != 2u || !module.classes.count(head)) continue;
            const auto& def = module.classes.at(head);
            if (!def.generic || !def.is_interface || !def.abstract || def.enclosing || def.initializer) continue;
            bool args_ok = true;
            for (size_t i = 1; i < parsed.children.size(); ++i) {
                if (!local_generic_arg_supported(module, parsed.children[i])) {
                    args_ok = false;
                    break;
                }
            }
            if (!args_ok) continue;
            if (metadata::generic_detail::match_interface(module.pe, module.tables, parsed, active_links, parsed) !=
                metadata::generic_detail::InterfaceMatch::Exact)
                continue;
            if (local_specs.size() >= 256) throw metadata::ParseError{7, 0, "dynamic interface limit"};
            local_specs.emplace(token, std::move(parsed));
        } catch (const metadata::ParseError& error) {
            if (error.status == 7) throw;
            // Defer tampered status=3 errors until check_fault when a method actually touches this TypeSpec.
        }
    }

    if (bcl_specs.empty() && local_specs.empty()) return false;

    const auto normalize = [](std::vector<uint32_t>& list) {
        std::sort(list.begin(), list.end());
        list.erase(std::unique(list.begin(), list.end()), list.end());
    };

    for (const auto& entry : bcl_specs) {
        auto& desc = module.classes[entry.first];
        desc.is_interface = true;
        desc.abstract = true;
        desc.attributes = 0x000000a1u;
    }
    for (const auto& entry : local_specs) {
        const uint32_t head = entry.second.children[0].type_token;
        auto& desc = module.classes[entry.first];
        desc.is_interface = true;
        desc.abstract = true;
        desc.attributes = module.classes.at(head).attributes;
    }

    // Compute pairwise interface-to-interface variance/inheritance edges.
    for (const auto& lhs : bcl_specs) {
        auto& edges = module.classes.at(lhs.first).interfaces;
        for (const auto& rhs : bcl_specs) {
            if (lhs.first == rhs.first) continue;
            if (bcl_contract_assignable(module.classes, rhs.second, lhs.second)) edges.push_back(rhs.first);
        }
        normalize(edges);
    }
    for (const auto& lhs : local_specs) {
        auto& edges = module.classes.at(lhs.first).interfaces;
        for (const auto& rhs : local_specs) {
            if (lhs.first == rhs.first) continue;
            try {
                if (metadata::generic_detail::match_interface(module.pe, module.tables, lhs.second, active_links,
                                                              rhs.second) !=
                    metadata::generic_detail::InterfaceMatch::None)
                    edges.push_back(rhs.first);
            } catch (const metadata::ParseError& error) {
                if (error.status == 7) throw;
            }
        }
        normalize(edges);
    }

    // Collect direct TypeSpec InterfaceImpls for local TypeDefs.
    std::map<uint32_t, std::vector<uint32_t>> direct_specs;
    for (uint32_t row = 1; row <= module.tables.count(9); ++row) {
        const uint32_t coded = module.tables.get(9, row, 1);
        if ((coded & 3u) != 2u) continue;
        const uint32_t spec = 0x1b000000u | (coded >> 2);
        if (!bcl_specs.count(spec) && !local_specs.count(spec)) continue;
        direct_specs[0x02000000u | module.tables.get(9, row, 0)].push_back(spec);
    }

    // Propagate direct + inherited + variant interface closures to local classes.
    for (auto& item : module.classes) {
        if ((item.first >> 24) != 2u || item.second.generic || item.second.is_interface ||
            !item.second.instance_supported)
            continue;
        bool added = false;
        uint32_t current = item.first;
        for (size_t depth = 0; depth < 64 && (current >> 24) == 2u && module.classes.count(current); ++depth) {
            const auto found = direct_specs.find(current);
            if (found != direct_specs.end()) {
                for (const uint32_t spec : found->second) {
                    item.second.interfaces.push_back(spec);
                    const auto& closure = module.classes.at(spec).interfaces;
                    item.second.interfaces.insert(item.second.interfaces.end(), closure.begin(), closure.end());
                    added = true;
                }
            }
            current = module.classes.at(current).base;
        }
        if (added) normalize(item.second.interfaces);
    }
    return true;
}

}  // namespace novaclr::vm::typed::dynamic_variance

#endif
