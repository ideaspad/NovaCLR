#include "vm/reflection/catalog.h"

#include "metadata/generic_constraints.h"

#include <map>
#include <set>
#include <utility>

namespace novaclr::vm::reflection {
namespace {

using metadata::ElementType;
using metadata::ParseError;
using metadata::Tables;
using metadata::TypeNode;
constexpr uint32_t mask = 0xffffff;
constexpr uint32_t max_arity = 64;

uint32_t declaring_type(const Tables& tables, uint32_t method) {
    // Empty TypeDef method lists share their first RID with the next type.
    uint32_t lo = 1, hi = tables.count(2) + 1;
    while (lo < hi) {
        const auto mid = lo + (hi - lo) / 2;
        if (tables.get(2, mid, 5) <= method) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    if (lo <= 2) {
        throw ParseError{5, tables.offset(6, method, 0), "reflection: global method"};
    }
    return 0x02000000u | (lo - 1);
}

void read_parameters(const Tables& tables, MethodInfo& method) {
    const auto type_key = (method.declaring_type & mask) << 1;
    const auto method_key = ((method.token & mask) << 1) | 1;
    if (tables.count(42) > 65536 || tables.count(44) > 262144) {
        const auto table = tables.count(42) > 65536 ? 42 : 44;
        throw ParseError{7, tables.count_offset(table), "reflection: generic table limit"};
    }
    for (uint32_t row = 1; row <= tables.count(42); ++row) {
        const auto owner = tables.get(42, row, 2);
        if (owner != type_key && owner != method_key) {
            continue;
        }
        const auto flags = tables.get(42, row, 1);
        auto& params = owner == type_key ? method.type_parameters : method.method_parameters;
        if (params.size() >= max_arity) {
            throw ParseError{7, tables.offset(42, row, 0), "reflection: generic arity limit"};
        }
        if (tables.get(42, row, 0) != params.size()) {
            throw ParseError{3, tables.offset(42, row, 0), "reflection: invalid generic parameter"};
        }
        if ((flags & ~0x3fu) || (flags & 3) == 3 || (owner == method_key && (flags & 3)) ||
            (flags & 12) == 12) {
            throw ParseError{3, tables.offset(42, row, 1), "reflection: invalid generic flags"};
        }
        params.push_back({0x2a000000u | row, flags, tables.string(tables.get(42, row, 3)), {}});
    }
    std::map<uint32_t, GenericParameter*> indexed;
    for (auto group : {&method.type_parameters, &method.method_parameters}) {
        for (auto& param : *group) {
            indexed.emplace(param.token & mask, &param);
        }
    }
    if (indexed.empty()) {
        return;
    }
    std::set<std::pair<uint32_t, uint32_t>> seen;
    for (uint32_t row = 1; row <= tables.count(44); ++row) {
        const auto param = tables.get(44, row, 0);
        const auto found = indexed.find(param);
        if (found == indexed.end()) {
            continue;
        }
        const auto coded = tables.get(44, row, 1);
        constexpr uint32_t tags[] = {0x02000000, 0x01000000, 0x1b000000};
        if (!coded || (coded & 3) == 3 || !seen.emplace(param, coded).second) {
            throw ParseError{3, tables.offset(44, row, 1), "reflection: invalid generic constraint"};
        }
        found->second->constraints.push_back(tags[coded & 3] | (coded >> 2));
    }
}

void read_slots(const metadata::PeView& pe, const Tables& tables, MethodInfo& method) {
    const auto rid = method.token & mask;
    const auto range = tables.blob(tables.get(6, rid, 4));
    const metadata::SignatureContext scope{tables.count(2), tables.count(1),
        static_cast<uint32_t>(method.type_parameters.size()),
        static_cast<uint32_t>(method.method_parameters.size())};
    auto slots = metadata::generic_detail::slots(pe, range, scope, (method.attributes & 0x10) != 0);
    method.result.type = std::move(slots.children[0]);
    method.parameters.resize(slots.children.size() - 1);
    for (size_t i = 0; i < method.parameters.size(); ++i) {
        method.parameters[i].type = std::move(slots.children[i + 1]);
    }
    const auto first = tables.get(6, rid, 5);
    const auto end = rid == tables.count(6) ? tables.count(8) + 1 : tables.get(6, rid + 1, 5);
    for (uint32_t row = first; row < end; ++row) {
        const auto position = tables.get(8, row, 1);
        if (position > method.parameters.size()) {
            throw ParseError{3, tables.offset(8, row, 1), "reflection: invalid parameter position"};
        }
        auto& param = position ? method.parameters[position - 1] : method.result;
        if (param.token) {
            throw ParseError{3, tables.offset(8, row, 1), "reflection: duplicate parameter position"};
        }
        param.token = 0x08000000u | row;
        param.attributes = tables.get(8, row, 0);
        param.name = tables.string(tables.get(8, row, 2));
    }
}

// The metadata checker has validated the input arguments. Charge their
// expanded size again at each occurrence before copying any subtrees.
class BindingContext {
public:
    BindingContext(const std::vector<TypeNode>& types, const std::vector<TypeNode>& methods)
        : types_(types), methods_(methods) {}

    void bind(MethodInfo& info) {
        for (const auto& arg : types_) {
            charge_argument(arg, 0);
        }
        for (const auto& arg : methods_) {
            charge_argument(arg, 0);
        }
        substitute(info.result.type, 0);
        for (auto& param : info.parameters) {
            substitute(param.type, 0);
        }
        info.type_arguments = types_;
        info.method_arguments = methods_;
    }

private:
    void charge_argument(const TypeNode& node, unsigned depth) {
        if (!remaining_ || depth >= 64) {
            throw ParseError{7, node.file_offset, "reflection: expanded signature limit"};
        }
        --remaining_;
        if ((node.kind != ElementType::GenericInst && !node.children.empty()) ||
            !node.sizes.empty() || !node.lower_bounds.empty()) {
            throw ParseError{3, node.file_offset, "reflection: invalid closed type argument"};
        }
        for (const auto& child : node.children) {
            charge_argument(child, depth + 1);
        }
    }

    void substitute(TypeNode& slot, unsigned depth) {
        if (slot.kind == ElementType::Var || slot.kind == ElementType::MethodVar) {
            const auto& source = slot.kind == ElementType::Var ? types_ : methods_;
            if (slot.variable >= source.size()) {
                throw ParseError{3, slot.file_offset, "reflection: missing generic argument"};
            }
            const auto& argument = source[slot.variable];
            charge_argument(argument, depth);
            slot = argument;
            return;
        }
        if (!remaining_ || depth >= 64) {
            throw ParseError{7, slot.file_offset, "reflection: expanded signature limit"};
        }
        --remaining_;
        for (auto& child : slot.children) {
            substitute(child, depth + 1);
        }
    }

    const std::vector<TypeNode>& types_;
    const std::vector<TypeNode>& methods_;
    size_t remaining_ = 4096;
};

}  // namespace

MethodInfo Catalog::method_info(uint32_t token) const {
    const auto rid = token & mask;
    if ((token >> 24) != 6 || !rid || rid > image_.methods.size()) {
        throw ParseError{3, 0, "reflection: invalid MethodDef token"};
    }
    const auto& entry = image_.methods[rid - 1];
    if (entry.name == ".ctor" || entry.name == ".cctor") {
        throw ParseError{5, entry.signature_offset, "reflection: constructor is not MethodInfo"};
    }
    MethodInfo info;
    info.token = token;
    info.declaring_type = declaring_type(tables_, rid);
    info.attributes = entry.flags;
    info.name = entry.name;
    read_parameters(tables_, info);
    read_slots(pe_, tables_, info);
    return info;
}

MethodInfo Catalog::make_method(uint32_t token, const std::vector<TypeNode>& declaring,
                                const std::vector<TypeNode>& arguments) const {
    auto info = method_info(token);
    if ((declaring.empty() && arguments.empty()) || declaring.size() != info.type_parameters.size() ||
        arguments.size() != info.method_parameters.size()) {
        throw ParseError{5, tables_.offset(6, token & mask, 4), "reflection: wrong generic argument count"};
    }
    metadata::validate_generic_method_constraints(pe_, tables_, token, declaring, arguments);
    BindingContext(declaring, arguments).bind(info);
    return info;
}

MethodInfo Catalog::resolve_method_spec(uint32_t token, const std::vector<TypeNode>& caller_types,
                                        const std::vector<TypeNode>& caller_methods) const {
    if ((token >> 24) != 43) {
        throw ParseError{3, 0, "reflection: expected MethodSpec token"};
    }
    auto closed = metadata::close_method_spec(pe_, tables_, token, caller_types, caller_methods);
    auto info = method_info(closed.method_token);
    BindingContext(closed.declaring_arguments, closed.arguments).bind(info);
    return info;
}

}  // namespace novaclr::vm::reflection
