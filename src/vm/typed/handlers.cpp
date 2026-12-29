#include "vm/typed/plan.h"

#include "bcl/net10/corelib.h"
#include "metadata/assembly_refs.h"
#include "metadata/pe.h"
#include "vm/semantics/exceptions.h"
#include "vm/typed/custom_exception.h"
#include "vm/typed/linked_signature.h"
#include "vm/typed/exception_catalog.h"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <limits>
#include <map>
#include <string_view>
#include <utility>
#include <vector>

namespace novaclr::vm::typed {
namespace {

// Only VM faults known to denote managed exceptions take part in search.
// Do not let a catch-all absorb diagnostics such as budget or verifier errors.
constexpr std::string_view system_prefix = "System.";

using exception_catalog::ExceptionClass;
using exception_catalog::hierarchy;

constexpr bool catalog_ordered() {
    std::string_view previous;
    for (const auto& entry : hierarchy) {
        if (entry.name <= previous) {
            return false;
        }
        previous = entry.name;
    }
    return true;
}
static_assert(catalog_ordered(), "Exception names must be unique and sorted");

constexpr const ExceptionClass* lookup(std::string_view name) noexcept {
    std::size_t low = 0, high = std::size(hierarchy);
    while (low < high) {
        const auto mid = low + (high - low) / 2;
        if (hierarchy[mid].name < name) {
            low = mid + 1;
        } else {
            high = mid;
        }
    }
    return low < std::size(hierarchy) && hierarchy[low].name == name ? &hierarchy[low] : nullptr;
}

// The assignability walk is also used while searching for a handler. A bad
// catalog must not introduce a cycle or a silently uncatchable exception.
constexpr bool valid_ancestry() {
    for (const auto& entry : hierarchy) {
        const auto* current = &entry;
        for (std::size_t depth = 0; !current->base.empty(); ++depth) {
            current = lookup(current->base);
            if (!current || current->sealed || depth >= std::size(hierarchy)) {
                return false;
            }
        }
        if (current->name != "Exception") {
            return false;
        }
    }
    return true;
}
static_assert(valid_ancestry(), "Invalid framework exception hierarchy");

std::string_view system_name(std::string_view full_name) noexcept {
    if (full_name.substr(0, 17) == "Microsoft.CSharp." ||
        full_name.substr(0, 22) == "Microsoft.VisualBasic.") return full_name;
    if (full_name.compare(0, system_prefix.size(), system_prefix) != 0) {
        return {};
    }
    full_name.remove_prefix(system_prefix.size());
    return full_name;
}

uint32_t index_of(const Function& function, uint32_t offset) {
    if (offset == function.method->il_size) {
        return static_cast<uint32_t>(function.code.size());
    }
    const auto it = std::lower_bound(function.code.begin(), function.code.end(), offset,
        [](const Instruction& ins, uint32_t key) { return ins.il < key; });
    if (it == function.code.end() || it->il != offset) {
        fail(function.method->token, offset, 3, "exception boundary inside instruction");
    }
    return static_cast<uint32_t>(it - function.code.begin());
}

const ExceptionClass* framework_exception(const Module& module, uint32_t token) {
    const auto row = token & 0xffffff;
    if (token >> 24 != 1 || row == 0 || row > module.tables.count(1)) {
        return nullptr;
    }
    const auto name = module.tables.string(module.tables.get(1, row, 1));
    const auto ns = module.tables.string(module.tables.get(1, row, 2));
    constexpr std::string_view suffix = "Exception";
    if (name.find('.') != std::string_view::npos || name.size() < suffix.size() ||
        name.substr(name.size() - suffix.size()) != suffix) {
        return nullptr;
    }
    const ExceptionClass* entry = nullptr;
    if (ns == "System") {
        entry = lookup(name);
    } else {
        if (ns != "Microsoft.CSharp.RuntimeBinder" && ns != "Microsoft.VisualBasic.FileIO" &&
            ns.compare(0, system_prefix.size(), system_prefix) != 0) return nullptr;
        for (const auto& candidate : hierarchy) {
            const std::string_view qualified = candidate.qualified;
            const auto split = qualified.rfind('.');
            if (qualified.substr(split + 1) == name && qualified.substr(0, split) == ns) {
                entry = &candidate;
                break;
            }
        }
    }
    if (!entry) return nullptr;
    if (entry->scope.empty()) {
        return bcl::net10::is_runtime_ref(module.tables, row, module.image.bytes, ns, name)
            ? entry : nullptr;
    }
    const auto scope = module.tables.get(1, row, 0);
    if ((scope & 3u) != 2 || !(scope >> 2) || (scope >> 2) > module.tables.count(35)) {
        return nullptr;
    }
    return metadata::read_assembly_ref(module.pe, module.tables, scope >> 2) == entry->scope
        ? entry : nullptr;
}

struct Chain {
    uint32_t root = 0;
    bool includes = false;
};

// Local TypeDefs, linked TypeRefs and private ancestor keys are all
// plan identities. Only an unprojected TypeRef can be a framework root.
Chain trace(const std::map<uint32_t, Class>& classes, uint32_t token, uint32_t expected) noexcept {
    bool includes = false;
    for (unsigned depth = 0; token >> 24 == 2 || classes.count(token); ++depth) {
        const auto it = classes.find(token);
        if (depth >= 64 || it == classes.end()) {
            return {};
        }
        const auto& info = it->second;
        if (info.is_interface || info.generic || info.delegate || info.value_type ||
            (depth != 0 && info.sealed)) {
            return {};
        }
        includes = includes || token == expected;
        token = info.base;
    }
    return token >> 24 == 1 ? Chain{token, includes} : Chain{};
}

// Linked CoreLib catch clauses name their own TypeDefs. Do not confer
// framework exception identity on same-named application TypeDefs.
const char* core_catch(const Module& module, uint32_t token) {
    const auto& t = module.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 2 || !row || row > t.count(2) || !linked_core_module(module) ||
        t.get(2, row, 0) != 0x102001u || t.string(t.get(2, row, 2)) != "System" ||
        module.classes.at(token).generic || module.classes.at(token).enclosing) return nullptr;
    const auto name = t.string(t.get(2, row, 1));
    if (name != "Exception" && name != "OperationCanceledException" && name != "MissingMethodException")
        return nullptr;
    const auto* known = lookup(name);
    return known ? known->qualified : nullptr;
}

void validate_type(const Module& module, uint32_t method, uint32_t il, uint32_t token) {
    const auto table = token >> 24;
    const auto row = token & 0xffffff;
    if ((table == 1 || table == 2) && (!row || row > module.tables.count(table))) {
        fail(method, il, 3, "invalid catch type row");
    }
    if (!catch_all(module, token) && !exception_base(module, token)) {
        fail(method, il, 5, "unsupported catch type or assembly");
    }
}

void decode_sections(const Module& module, const Function& function,
                     std::size_t start, std::size_t end, std::vector<Handler>& handlers) {
    const auto& method = *function.method;
    const auto& bytes = module.image.bytes;
    const metadata::ByteReader reader(bytes, {start, end - start});
    // Each nonempty section consumes at least one clause. Bound copies and
    // pairwise range checks across the whole chain, not just per section.
    std::size_t remaining = 256;
    std::vector<uint8_t> scratch;
    for (auto pos = start; pos < end;) {
        if (end - pos < 4) {
            fail(method.token, 0, 3, "truncated exception section header");
        }
        const auto flags = reader.read8(pos);
        const bool more = (flags & 0x80) != 0;
        const bool fat = (flags & 0x40) != 0;
        const std::size_t size = fat ? reader.read32(pos) >> 8 : reader.read8(pos + 1);
        const std::size_t stride = fat ? 24 : 12;
        // Both supported formats end on a four-byte boundary.
        if ((flags & 0x3f) != 1 || size <= 4 || size > end - pos ||
            (size - 4) % stride || more != (size < end - pos)) {
            fail(method.token, 0, 3, "invalid exception section chain");
        }
        const auto count = (size - 4) / stride;
        if (count > remaining) {
            fail(method.token, 0, 5, "exception clause limit");
        }
        remaining -= count;
        const auto* data = bytes.data() + pos;
        if (more) {
            scratch.assign(data, data + size);
            scratch.front() &= 0x7f;
            data = scratch.data();
        }
        semantics::Regions regions;
        const auto status = regions.decode_typed(data, size, static_cast<uint32_t>(method.il_size));
        if (status == semantics::RegionStatus::Malformed) {
            fail(method.token, 0, 3, "invalid exception ranges");
        }
        if (status != semantics::RegionStatus::Ok) {
            fail(method.token, 0, 5, "unsupported exception section");
        }
        if (pos == start) {
            handlers.reserve(count);
        }
        for (const auto& clause : regions.clauses()) {
            const Handler handler{
                index_of(function, clause.guarded.begin), index_of(function, clause.guarded.end),
                index_of(function, clause.handler.begin), index_of(function, clause.handler.end),
                clause.catch_token,
                clause.filter == UINT32_MAX ? UINT32_MAX : index_of(function, clause.filter),
                clause.fault
            };
            if (handler.filter != UINT32_MAX &&
                (handler.filter >= handler.handler || function.code[handler.handler - 1].op != 0xfe11)) {
                fail(method.token, clause.handler.begin, 3, "filter must terminate with endfilter");
            }
            // CoreCLR 10.0.10 exposes only the first section's clauses to
            // reflection and execution. Keep later sections out of search.
            if (pos == start) {
                if (clause.catch_token &&
                    (function.origin != &module.image || !core_catch(module, clause.catch_token))) {
                    validate_type(module, method.token, clause.handler.begin, clause.catch_token);
                }
                handlers.push_back(handler);
            } else if (handler.filter != UINT32_MAX &&
                       std::none_of(handlers.begin(), handlers.end(), [&](const Handler& active) {
                           return active.filter != UINT32_MAX && active.handler == handler.handler;
                       })) {
                // A later table cannot authorize an otherwise orphaned
                // endfilter, even if the affected block is unreachable.
                fail(method.token, clause.handler.begin, 3, "endfilter outside active filter");
            }
        }
        pos += size;
    }
}

}  // namespace

const char* framework_exception_name(const Module& module, uint32_t token) {
    const auto* known = framework_exception(module, token);
    return known ? known->qualified : core_catch(module, token);
}

bool catch_all(const Module& module, uint32_t token) {
    const auto row = token & 0xffffffu;
    return (token >> 24) == 1 && row && row <= module.tables.count(1) &&
           bcl::net10::is_object_ref(module.tables, row, module.image.bytes);
}

bool supports_exception_ctor(const Module& module, uint32_t token, unsigned arity) {
    const auto* known = framework_exception(module, token);
    return known && arity <= 2 && (known->constructors & (1u << arity)) != 0;
}

const char* default_exception_message(std::string_view name, unsigned arity) noexcept {
    const auto* known = lookup(system_name(name));
    if (!known || arity > 2) {
        return nullptr;
    }
    return arity ? known->null_message : known->message;
}

uint32_t exception_hresult(std::string_view name) noexcept {
    const auto* known = lookup(system_name(name));
    return known ? known->hresult : 0;
}

const char* exception_reason(std::string_view name) noexcept {
    // The diagnostic and caught object may outlive the caller's metadata view.
    if (name.compare(0, system_prefix.size(), system_prefix) == 0) {
        name.remove_prefix(system_prefix.size());
    }
    const auto* known = lookup(name);
    return known ? known->qualified : nullptr;
}

bool exception_assignable(std::string_view expected, std::string_view actual) noexcept {
    while (const auto* known = lookup(actual)) {
        if (actual == expected) {
            return true;
        }
        actual = known->base;
    }
    return false;
}

uint32_t exception_base(const Module& module, uint32_t token) {
    const auto chain = trace(module.classes, token, 0);
    const auto* entry = framework_exception(module, chain.root);
    return entry && (token == chain.root || !entry->sealed) ? chain.root : 0;
}

bool exception_assignable(const Module& module, uint32_t expected, uint32_t actual) {
    const auto chain = trace(module.classes, actual, expected);
    const auto* entry = framework_exception(module, chain.root);
    if (!entry || (actual != chain.root && entry->sealed)) {
        return false;
    }
    if (module.classes.count(expected)) {
        return chain.includes;
    }
    const auto* target = framework_exception(module, expected);
    return target && exception_assignable(target->name, entry->name);
}

bool catches(const Plan& plan, uint32_t catch_type, const char* reason) noexcept {
    if (!reason || plan.classes.count(catch_type)) return false;
    const auto type = plan.types.find(catch_type);
    // Imported framework catches carry a checked plan-local type key.
    // The private linked scope can also contain a verified CoreLib TypeDef.
    const bool core = catch_type >> 24 == 2 && plan.image &&
        plan.image->assembly_name == "System.Private.CoreLib" &&
        type != plan.types.end() && type->second == Type{Kind::Exception, catch_type};
    if (!core && catch_type >> 24 != 1 && (catch_type >> 24 != 0xe4 || type == plan.types.end() ||
        (type->second != Type{Kind::Object} && type->second != Type{Kind::Exception, catch_type}))) return false;
    if (type != plan.types.end() && type->second == Type{Kind::Object}) return true;
    const auto it = plan.exceptions.find(catch_type);
    return it != plan.exceptions.end() &&
           exception_assignable(system_name(it->second), system_name(reason));
}

bool catches(const Plan& plan, uint32_t catch_type, uint32_t actual, const char* reason) noexcept {
    if (actual == 0) {
        return catches(plan, catch_type, reason);
    }
    const auto chain = trace(plan.classes, actual, catch_type);
    const auto root = plan.exceptions.find(chain.root);
    if (!reason || root == plan.exceptions.end()) {
        return false;
    }
    const auto* entry = lookup(system_name(root->second));
    if (!entry || (actual != chain.root && entry->sealed)) {
        return false;
    }
    return plan.classes.count(catch_type) ? chain.includes : catches(plan, catch_type, entry->qualified);
}

void decode_handlers(const Module& module, Function& function) {
    if (!function.method) {
        fail(0, 0, 3, "missing method for exception table");
    }
    const auto& method = *function.method;
    if (!method.has_sections) {
        function.handlers.clear();
        return;
    }
    const auto& bytes = module.image.bytes;
    if (method.body_offset > bytes.size() ||
        method.body_size > bytes.size() - method.body_offset) {
        fail(method.token, 0, 3, "invalid exception body range");
    }
    const auto end = method.body_offset + method.body_size;
    if (method.il_offset < method.body_offset || method.il_offset > end ||
        !method.il_size || method.il_size > end - method.il_offset ||
        method.il_size > std::numeric_limits<uint32_t>::max()) {
        fail(method.token, 0, 3, "invalid IL before exception section");
    }
    const auto code_end = method.il_offset + method.il_size;
    const auto padding = (4 - (code_end & 3)) & 3;
    if (end - code_end < padding + 4) {
        fail(method.token, 0, 3, "missing exception section");
    }
    const auto start = code_end + padding;
    if (function.code.empty() || function.code.front().il != 0 ||
        function.code.back().il >= method.il_size) {
        fail(method.token, 0, 3, "invalid instruction positions");
    }
    for (std::size_t i = 1; i < function.code.size(); ++i) {
        if (function.code[i - 1].il >= function.code[i].il) {
            fail(method.token, function.code[i].il, 3, "unordered instruction positions");
        }
    }

    std::vector<Handler> handlers;
    decode_sections(module, function, start, end, handlers);
    function.handlers = std::move(handlers);
}

}  // namespace novaclr::vm::typed
