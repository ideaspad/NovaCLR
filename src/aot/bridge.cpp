#include "aot/bridge.h"

#include "base/sha256.h"
#include "metadata/type_spec.h"
#include "vm/managed_calls.h"

#include <algorithm>
#include <utility>

namespace novaclr::aot {

const char* target_name() noexcept {
#if defined(__EMSCRIPTEN__) && defined(__wasm32__)
    return "wasm32-emscripten";
#elif defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__))
    return "x64-windows";
#elif defined(__linux__) && defined(__x86_64__)
    return "x64-linux";
#elif defined(__APPLE__) && defined(__aarch64__)
    return "arm64-macos";
#else
    return "";
#endif
}

bool compatible(const Package& package, const metadata::Image& image) noexcept {
    return !package.target.empty() && package.target == target_name() &&
           package.pointer_bits == sizeof(void*) * 8 && package.abi_version == 1 &&
           package.ir_version == scalar_ir_version && package.root_map_version == 1 &&
           package.return_version == 1 &&
           package.sha256 == base::sha256(image.bytes.data(), image.bytes.size());
}

bool supports_frame(const ir::Function& function) noexcept {
    return ir::is_valid_frame(function) &&
           (function.method->supported || function.method->narrow_scalar) &&
           function.frame.uniform.kind == ir::stack::Kind::I32 &&
           function.frame.result.kind == ir::stack::Kind::I32 &&
           !function.generic_arity && function.initializer == UINT32_MAX &&
           function.module_initializer == UINT32_MAX;
}

static bool supports_static_root(const ir::Function& function) noexcept {
    return ir::is_valid_frame(function) &&
           (function.method->supported || function.method->narrow_scalar) &&
           function.frame.uniform.kind == ir::stack::Kind::I32 &&
           function.frame.result.kind == ir::stack::Kind::I32 &&
           !function.generic_arity && !function.initializer_body && !function.bootstrap;
}

static bool same_body(const Method& method, const ir::Function& function,
                      bool static_helper = false) noexcept {
    const auto* definition = function.method;
    if (method.type != definition->type || method.name != definition->name ||
        method.signature != definition->signature ||
        method.parameter_count != function.frame.argument_count ||
        method.register_count != function.frame.register_count() ||
        method.code.size() != function.code.size() || method.switches != function.switches) {
        return false;
    }
    for (size_t i = 0; i < method.code.size(); ++i) {
        const auto& a = method.code[i];
        const auto& b = function.code[i];
        const bool transient = a.op == ir::Op::Call ||
            (static_helper && (a.op == ir::Op::LoadStatic || a.op == ir::Op::StoreStatic ||
                               a.op == ir::Op::LoadStaticAddr));
        if (a.op != b.op || a.il_offset != b.il_offset || a.dst != b.dst ||
            a.a != b.a || a.b != b.b ||
            (!transient && (a.target != b.target || a.immediate != b.immediate))) {
            return false;
        }
    }
    return true;
}

static bool matches_static_root(const Method& method, const ir::Function& function) noexcept {
    if (!supports_static_root(function) || !method.entry || !same_body(method, function, false) ||
        method.token != function.method->token) {
        return false;
    }
    for (size_t i = 0; i < method.code.size(); ++i) {
        if (method.code[i].immediate != function.code[i].immediate) {
            return false;
        }
    }
    return true;
}

bool same_shape(const Method& method, const ir::Function& function) noexcept {
    return supports_frame(function) && method.entry && same_body(method, function);
}

bool matches(const Method& method, const ir::Function& function) noexcept {
    if (!same_shape(method, function) || method.token != function.method->token) {
        return false;
    }
    // Function indices depend on the chosen compilation roots. Compare
    // module-local MethodDef tokens after checking the DLL digest.
    for (size_t i = 0; i < method.code.size(); ++i) {
        if (method.code[i].immediate != function.code[i].immediate) {
            return false;
        }
    }
    return true;
}

Plan::Plan(const metadata::Image& image, const ir::Program& program, const Package& package,
           const std::vector<uint32_t>& interpret) : program_(&program) {
    const bool accepted = !program.linked && package.stable_calls && compatible(package, image);
    slots_.reserve(program.functions.size());
    for (size_t i = 0; i < program.functions.size(); ++i) {
        const auto& function = program.functions[i];
        if (!program.owns_frame(i) || function.image != &image || !ir::is_valid_frame(function)) {
            slots_.push_back({nullptr, Reason::Incompatible});
            continue;
        }
        const auto token = function.method->token;
        const auto row = token & 0x00ffffffu;
        if (std::find(interpret.begin(), interpret.end(), token) != interpret.end()) {
            slots_.push_back({nullptr, Reason::InterpreterRequested});
            continue;
        }
        if (!accepted || row == 0 || row > image.methods.size() ||
            function.method != &image.methods[row - 1]) {
            slots_.push_back({nullptr, Reason::Incompatible});
            continue;
        }
        Slot slot{nullptr, Reason::Missing};
        for (const auto& item : package.methods) {
            if (item.token != token) {
                continue;
            }
            if (slot.reason != Reason::Missing) {
                slot = {nullptr, Reason::Ambiguous};
                break;
            }
            slot = matches(item, function) ? Slot{item.entry, Reason::Compiled}
                                           : Slot{nullptr, Reason::Incompatible};
        }
        slots_.push_back(slot);
    }
}

Plan Plan::wide_callbacks(const metadata::Image& image, const ir::Program& program,
                          const Package& package, const std::vector<uint32_t>& tokens) {
    const auto indices = ir::wide_callback_indices(image, program, 1, tokens);
    Plan plan(image, program, package);
    std::vector<bool> selected(plan.slots_.size());
    for (const auto index : indices) selected[index] = true;
    for (size_t i = 1; i < plan.slots_.size(); ++i) {
        auto& slot = plan.slots_[i];
        if (slot.entry && !selected[i]) slot = {nullptr, Reason::InterpreterRequested};
    }
    return plan;
}

interp::Options Plan::options() noexcept {
    interp::Options result;
    result.user = static_cast<Trace*>(this);
    result.select = [](void* user, const ir::Program& program, uint32_t index) -> interp::Entry {
        const auto& plan = *static_cast<Plan*>(static_cast<Trace*>(user));
        return plan.program_ == &program && index < plan.slots_.size()
                   ? plan.slots_[index].entry : nullptr;
    };
    return result;
}

// Validate the exact images and ordered bindings before considering any
// native entry. A stale entry can then be declined independently of peers.
template<class Manifest, class Validate>
static bool bind_graph(const ir::Program& graph, const Manifest& package, bool interpret, Slot& slot,
                       Validate validate, size_t* binding_row = nullptr, bool integer_graph = false,
                       bool static_graph = false, bool byref_graph = false) {
    const auto& entries = package.caller.methods;
    if (!graph.linked || (!static_graph && graph.functions.size() < 2) || graph.functions.empty() ||
        !package.caller.stable_calls || package.bindings.size() != entries.size()) return false;
    const auto& root = graph.functions.front();
    if (!graph.owns_frame(0) || !(static_graph ? supports_static_root(root) : supports_frame(root)) ||
        !root.method->supported || !compatible(package.caller, *root.image)) return false;
    size_t row = entries.size();
    for (size_t i = 0; i < entries.size(); ++i) {
        if (entries[i].token != root.method->token) continue;
        if (row != entries.size()) {
            slot.reason = Reason::Ambiguous;
            return false;
        }
        row = i;
    }
    if (row == entries.size()) {
        slot.reason = Reason::Missing;
        return false;
    }
    const auto& method = entries[row];
    const auto& order = package.bindings[row];
    if (order.size() != graph.functions.size() - 1) return false;
    for (size_t i = 1; i < graph.functions.size(); ++i) {
        const auto& fn = graph.functions[i];
        if (!graph.owns_frame(i) || !fn.image || (!static_graph && fn.image == root.image) ||
            !ir::is_valid_frame(fn) ||
            (!static_graph && (fn.initializer != UINT32_MAX || fn.module_initializer != UINT32_MAX)) ||
            fn.generic_arity || !validate(i, fn, order[i - 1])) return false;
    }
    // Unlike single-image multi-root compilation, each root has its own
    // verified index. Require every MemberRef to retain its exact binding.
    bool valid_root = static_graph ? matches_static_root(method, root) : matches(method, root);
    for (size_t pc = 0; pc < root.code.size(); ++pc) {
        const auto& call = root.code[pc];
        if (call.op != ir::Op::Call) continue;
        if (!call.target || call.target >= graph.functions.size()) return false;
        const auto& target = graph.functions[call.target];
        if (static_graph && target.image == root.image) {
            if (call.immediate != target.method->token) return false;
        } else if (call.immediate >> 24 != 10) {
            return false;
        }
        if (byref_graph) {
            if (target.byref_signature().slots.empty()) return false;
        } else if (!(integer_graph ? target.integer_signature() : target.wide_signature())) {
            return false;
        }
        if (valid_root && call.target != method.code[pc].target) valid_root = false;
    }
    if (valid_root)
        slot = interpret ? Slot{nullptr, Reason::InterpreterRequested} : Slot{method.entry, Reason::Compiled};
    if (binding_row) *binding_row = row;
    return true;
}

static bool bind_graph(const ir::Program& graph, const WidePackage& package, bool interpret, Slot& slot) {
    if (package.version != wide_bridge_version) return false;
    return bind_graph(graph, package, interpret, slot,
        [&](size_t i, const ir::Function& fn, uint32_t token) {
            const auto& bytes = fn.image->bytes;
            return fn.image == graph.functions[1].image && token == fn.method->token &&
                   (i != 1 || package.dependency == base::sha256(bytes.data(), bytes.size()));
        });
}

WidePlan::WidePlan(const vm::WideBridge& bridge, const WidePackage& package, bool interpret)
    : program_(&bridge.program()) {
    bind_graph(*program_, package, interpret, root_);
}

interp::Result WidePlan::execute(const int32_t* args, uint32_t count, interp::Options options) noexcept {
    auto* trace = static_cast<Trace*>(this);
    if (options.user && options.user != trace) return {2, 0, nullptr, 0, "invalid bridge observer", 0};
    options.user = trace;
    return interp::WideDispatch::execute(*program_, args, count, options, root_.entry);
}

static bool match_byref_tags(const std::vector<ByRefParamTag>& tags,
                             const ir::ByRefFunctionSig& sig) noexcept {
    if (tags.size() != sig.slots.size()) return false;
    for (size_t i = 0; i < tags.size(); ++i) {
        const auto& a = tags[i];
        const auto& b = sig.slots[i];
        if (a.element_type != b.element_type || a.byref != b.byref ||
            a.read_only != b.read_only || a.out_param != b.out_param) {
            return false;
        }
    }
    return true;
}

static bool matches_helper(const WideMethod& item, const ir::Program& graph, size_t index,
                           ir::IntegerScope scope = ir::IntegerScope::DirectWide,
                           const ir::ByRefLayout* byref_layout = nullptr,
                           const std::vector<ByRefParamTag>* helper_tags = nullptr) noexcept {
    const auto& fn = graph.functions[index];
    const bool byref_graph = scope == ir::IntegerScope::ByRefGraph;
    const bool static_graph = scope == ir::IntegerScope::StaticGraph || byref_graph;
    const bool mixed = scope == ir::IntegerScope::MixedInteger || scope == ir::IntegerScope::FloatGraph ||
                       static_graph;
    const auto& method = item.body;
    if (!item.entry || !item.entry->invoke || item.entry->token != fn.method->token ||
        method.entry || method.token != fn.method->token ||
        item.stack_capacity != fn.frame.stack_capacity || item.high_words != fn.high_words() ||
        !same_body(method, fn, static_graph))
        return false;
    if (byref_graph) {
        if (!byref_layout || !helper_tags || index >= byref_layout->functions.size()) return false;
        const auto& bsig = byref_layout->functions[index];
        if (!match_byref_tags(*helper_tags, bsig) || item.signature.size() != bsig.slots.size())
            return false;
        for (size_t s = 0; s < bsig.slots.size(); ++s) {
            if (item.signature[s] != bsig.slots[s].element_type) return false;
        }
    } else if (static_graph && (fn.initializer_body || fn.bootstrap)) {
        if (fn.frame.argument_count != 0 || !fn.frame.returns_void() ||
            item.signature.size() != 1 || item.signature[0] != static_cast<uint8_t>(metadata::ElementType::Void))
            return false;
    } else {
        const auto sig = mixed ? fn.integer_signature() : fn.wide_signature();
        if (!sig || item.signature.size() != sig.parameter_count + 1 ||
            !std::equal(item.signature.begin(), item.signature.end(), sig.slots))
            return false;
    }
    // A shared dependency method can have different call indices under
    // different roots. The generated code always calls through Frame::call.
    for (size_t pc = 0; pc < fn.code.size(); ++pc) {
        const auto& ins = fn.code[pc];
        if (ins.op == ir::Op::LoadStatic || ins.op == ir::Op::StoreStatic ||
            ins.op == ir::Op::LoadStaticAddr) {
            if (!static_graph || (ins.op == ir::Op::LoadStaticAddr && !byref_graph) ||
                method.code[pc].target != ins.immediate || method.code[pc].immediate != ins.immediate)
                return false;
            continue;
        }
        if (ins.op != ir::Op::Call) continue;
        if (!ins.target || ins.target >= graph.functions.size() ||
            method.code[pc].target != ins.immediate || method.code[pc].immediate != ins.immediate ||
            graph.functions[ins.target].frame.argument_count != ins.b) return false;
        const auto& target = graph.functions[ins.target];
        if (target.frame.returns_void()) {
            if (byref_graph) {
                if (ins.dst != UINT32_MAX) return false;
            } else if (!static_graph || !fn.initializer_body || fn.method->type != "<Module>" ||
                       !target.bootstrap || ins.dst != UINT32_MAX || target.image != fn.image) {
                return false;
            }
        }
        // A cross-image call's serialized token is the caller's MemberRef.
        // Its resolved MethodDef is checked in the per-root edge manifest.
        if (target.image == fn.image) {
            if (target.method->token != ins.immediate) return false;
        } else if (scope == ir::IntegerScope::DirectWide || ins.immediate >> 24 != 10) return false;
    }
    return true;
}

MixedWidePlan::MixedWidePlan(const vm::WideBridge& bridge, const MixedWidePackage& package, bool interpret_root,
                             const std::vector<uint32_t>& interpret_helpers)
    : program_(&bridge.program()), helpers_(program_->functions.size()),
      reasons_(program_->functions.size(), Reason::Incompatible) {
    if (package.version != wide_helper_version || !bind_graph(*program_, package.bridge, interpret_root, root_))
        return;
    for (size_t i = 1; i < helpers_.size(); ++i) {
        const auto& fn = program_->functions[i];
        const auto token = fn.method->token;
        if (std::find(interpret_helpers.begin(), interpret_helpers.end(), token) != interpret_helpers.end()) {
            reasons_[i] = Reason::InterpreterRequested;
            continue;
        }
        reasons_[i] = Reason::Missing;
        for (const auto& item : package.helpers) {
            if (item.body.token != token) continue;
            if (reasons_[i] != Reason::Missing) {
                helpers_[i] = nullptr;
                reasons_[i] = Reason::Ambiguous;
                break;
            }
            if (matches_helper(item, *program_, i)) {
                helpers_[i] = item.entry->invoke;
                reasons_[i] = Reason::Compiled;
            } else {
                reasons_[i] = Reason::Incompatible;
            }
        }
    }
}

MixedWidePlan::MixedWidePlan(const vm::WideBridge& bridge, const WideGroupPackage& package, bool interpret_root,
                             const std::vector<const metadata::Method*>& interpret_helpers)
    : MixedWidePlan(bridge, package, ir::IntegerScope::DirectWide, nullptr, interpret_root, interpret_helpers) {}

MixedWidePlan::MixedWidePlan(const vm::WideBridge& bridge, const WideChainPackage& package, bool interpret_root,
                             const std::vector<const metadata::Method*>& interpret_helpers)
    : MixedWidePlan(bridge, package.group, ir::IntegerScope::ChainedWide, &package.edges,
                    interpret_root, interpret_helpers) {}

MixedWidePlan::MixedWidePlan(const vm::WideBridge& bridge, const IntegerGraphPackage& package, bool interpret_root,
                             const std::vector<const metadata::Method*>& interpret_helpers)
    : MixedWidePlan(bridge, package.group, ir::IntegerScope::MixedInteger, &package.edges,
                    interpret_root, interpret_helpers) {}

MixedWidePlan::MixedWidePlan(const vm::WideBridge& bridge, const FloatGraphPackage& package, bool interpret_root,
                             const std::vector<const metadata::Method*>& interpret_helpers)
    : MixedWidePlan(bridge, package.group, ir::IntegerScope::FloatGraph, &package.edges,
                    interpret_root, interpret_helpers) {}

MixedWidePlan::MixedWidePlan(const vm::WideBridge& bridge, const StaticGraphPackage& package, bool interpret_root,
                             const std::vector<const metadata::Method*>& interpret_helpers)
    : MixedWidePlan(bridge, package.group, ir::IntegerScope::StaticGraph, &package.edges,
                    interpret_root, interpret_helpers, &package) {}

MixedWidePlan::MixedWidePlan(const vm::WideBridge& bridge, const ByRefGraphPackage& package, bool interpret_root,
                             const std::vector<const metadata::Method*>& interpret_helpers)
    : MixedWidePlan(bridge, package.statics.group, ir::IntegerScope::ByRefGraph, &package.statics.edges,
                    interpret_root, interpret_helpers, &package.statics, &package) {}

// Validate every required edge before admitting any generated function,
// including edges whose source will run in the interpreter.
static bool validate_edges(const ir::Program& graph, const std::vector<uint32_t>& slots,
                           const std::vector<WideEdge>* edges, bool integer_graph,
                           bool allow_empty = false, bool byref_graph = false) noexcept {
    size_t next = 0;
    for (size_t i = integer_graph ? 0 : 1; i < graph.functions.size(); ++i) {
        const auto& fn = graph.functions[i];
        for (size_t pc = 0; pc < fn.code.size(); ++pc) {
            const auto& call = fn.code[pc];
            if (call.op != ir::Op::Call) continue;
            if (!call.target || call.target >= graph.functions.size()) return false;
            const auto& callee = graph.functions[call.target];
            if (callee.image == fn.image) {
                if (call.immediate != callee.method->token) return false;
                continue;
            }
            const bool callee_ok = byref_graph ? !callee.byref_signature().slots.empty()
                                               : (integer_graph ? static_cast<bool>(callee.integer_signature())
                                                                : static_cast<bool>(callee.wide_signature()));
            if (!edges || next >= edges->size() || call.immediate >> 24 != 10 || !callee_ok)
                return false;
            const auto& edge = (*edges)[next++];
            if (edge.source != i || edge.pc != pc || edge.member != call.immediate ||
                edge.target.dependency != slots[call.target] || edge.target.token != callee.method->token)
                return false;
        }
    }
    return !edges || ((next || allow_empty) && next == edges->size());
}

static bool validate_static_manifest(const ir::Program& graph, const ir::StaticLayout& layout,
                                     const std::vector<std::array<uint8_t, 32>>& digests,
                                     std::vector<const metadata::Image*>& owners,
                                     const std::vector<StaticFieldEdge>& fields_row,
                                     const std::vector<StaticInitEdge>& inits_row,
                                     const std::vector<StaticTypeEdge>& types_row,
                                     bool& has_cross_field) noexcept {
    const auto* root_image = graph.functions.front().image;
    const auto root_slot = static_cast<uint32_t>(digests.size());
    if (layout.function_type.size() != graph.functions.size() ||
        layout.function_module_type.size() != graph.functions.size() ||
        types_row.size() != layout.types.size())
        return false;

    const auto match_owner = [&](const metadata::Image* image, uint32_t slot) noexcept -> bool {
        if (slot == root_slot) return image == root_image;
        if (slot >= owners.size() || image == root_image) return false;
        auto& bound = owners[slot];
        if (!bound) {
            const auto& bytes = image->bytes;
            if (digests[slot] != base::sha256(bytes.data(), bytes.size()) ||
                std::find(owners.begin(), owners.end(), image) != owners.end())
                return false;
            bound = image;
        }
        return bound == image;
    };

    std::vector<uint32_t> type_slots(layout.types.size(), UINT32_MAX);
    for (size_t t = 0; t < layout.types.size(); ++t) {
        const auto& desc = layout.types[t];
        const auto& item = types_row[t];
        if (!desc.image || !match_owner(desc.image, item.owner) ||
            item.type_token != desc.type_token || item.cctor_function != desc.cctor_function ||
            item.module_cctor_type != desc.module_cctor_type ||
            item.before_field_init != desc.before_field_init || item.word_count != desc.word_count)
            return false;
        type_slots[t] = item.owner;
    }

    size_t next_field = 0;
    for (size_t i = 0; i < graph.functions.size(); ++i) {
        const auto& fn = graph.functions[i];
        for (size_t pc = 0; pc < fn.code.size(); ++pc) {
            const auto& ins = fn.code[pc];
            if (ins.op != ir::Op::LoadStatic && ins.op != ir::Op::StoreStatic &&
                ins.op != ir::Op::LoadStaticAddr) continue;
            if (ins.target >= layout.fields.size() || next_field >= fields_row.size()) return false;
            const auto& f = layout.fields[ins.target];
            if (f.type_index >= layout.types.size()) return false;
            const auto& t = layout.types[f.type_index];
            const auto& edge = fields_row[next_field++];
            if (edge.source != i || edge.pc != pc || edge.member != ins.immediate ||
                edge.owner != type_slots[f.type_index] || edge.declaring_type != t.type_token ||
                edge.field_token != f.field_token || edge.element_type != f.element_type ||
                edge.write != (ins.op == ir::Op::StoreStatic) || edge.init_only != f.init_only)
                return false;
            if (t.image != fn.image) {
                if (ins.immediate >> 24 != 10) return false;
                has_cross_field = true;
            } else if (ins.immediate != f.field_token) {
                return false;
            }
        }
    }
    if (next_field != fields_row.size()) return false;

    size_t next_init = 0;
    for (size_t i = 0; i < graph.functions.size(); ++i) {
        const auto& fn = graph.functions[i];
        if (fn.initializer == UINT32_MAX && fn.module_initializer == UINT32_MAX) continue;
        if (next_init >= inits_row.size()) return false;
        const bool bfi = fn.initializer != UINT32_MAX &&
            layout.function_type[i] < layout.types.size() &&
            layout.types[layout.function_type[i]].before_field_init;
        const auto& edge = inits_row[next_init++];
        if (edge.function != i || edge.initializer != fn.initializer ||
            edge.module_initializer != fn.module_initializer || edge.before_field_init != bfi)
            return false;
    }
    return next_init == inits_row.size();
}

static bool validate_byref_manifest(const ir::Program& graph, const ir::ByRefLayout& layout,
                                    const std::vector<std::vector<ByRefParamTag>>& function_params_row) noexcept {
    if (layout.functions.size() != graph.functions.size() ||
        function_params_row.size() != graph.functions.size()) {
        return false;
    }
    for (size_t i = 0; i < graph.functions.size(); ++i) {
        if (!match_byref_tags(function_params_row[i], layout.functions[i])) {
            return false;
        }
    }
    return true;
}

MixedWidePlan::MixedWidePlan(const vm::WideBridge& bridge, const WideGroupPackage& package,
                             ir::IntegerScope scope, const std::vector<std::vector<WideEdge>>* edges,
                             bool interpret_root,
                             const std::vector<const metadata::Method*>& interpret_helpers,
                             const StaticGraphPackage* static_package,
                             const ByRefGraphPackage* byref_package)
    : program_(&bridge.program()),
      static_layout_((scope == ir::IntegerScope::StaticGraph || scope == ir::IntegerScope::ByRefGraph)
                         ? bridge.static_layout() : nullptr),
      byref_layout_(scope == ir::IntegerScope::ByRefGraph ? bridge.byref_layout() : nullptr),
      helpers_(program_->functions.size()),
      reasons_(program_->functions.size(), Reason::Incompatible) {
    const auto& digests = package.dependencies;
    const bool byref_graph = scope == ir::IntegerScope::ByRefGraph;
    const bool static_graph = scope == ir::IntegerScope::StaticGraph || byref_graph;
    const bool integer_graph = scope == ir::IntegerScope::MixedInteger ||
                               scope == ir::IntegerScope::FloatGraph || static_graph;
    const auto version = byref_graph ? byref_graph_version
                       : static_graph ? static_graph_version
                       : scope == ir::IntegerScope::FloatGraph ? float_graph_version
                       : scope == ir::IntegerScope::MixedInteger ? integer_graph_version
                       : edges ? wide_chain_version : wide_group_version;
    if (package.version != version || digests.size() < 2 ||
        (!static_graph && digests.size() >= helpers_.size()) ||
        (edges && edges->size() != package.bindings.size())) return;
    if (static_graph) {
        if (!static_layout_ || !static_package ||
            static_package->fields.size() != package.bindings.size() ||
            static_package->inits.size() != package.bindings.size() ||
            static_package->types.size() != package.bindings.size())
            return;
    } else if (bridge.static_layout()) {
        return;
    }
    if (byref_graph) {
        if (!byref_layout_ || !byref_package ||
            byref_package->helper_params.size() != package.helpers.size() ||
            byref_package->function_params.size() != package.bindings.size())
            return;
    } else if (bridge.byref_layout()) {
        return;
    }
    const auto root_slot = static_cast<uint32_t>(digests.size());
    std::vector<const metadata::Image*> owners(digests.size());
    std::vector<uint32_t> slots(helpers_.size());
    const auto validate = [&](size_t i, const ir::Function& fn, WideTarget target) {
        if (static_graph && target.dependency == root_slot) {
            if (fn.image != program_->functions.front().image || target.token != fn.method->token) return false;
            slots[i] = root_slot;
            return true;
        }
        if (target.dependency >= owners.size() || target.token != fn.method->token) return false;
        auto& owner = owners[target.dependency];
        if (!owner) {
            const auto& bytes = fn.image->bytes;
            if (digests[target.dependency] != base::sha256(bytes.data(), bytes.size()) ||
                std::find(owners.begin(), owners.end(), fn.image) != owners.end()) return false;
            owner = fn.image;
        }
        slots[i] = target.dependency;
        return owner == fn.image;
    };
    Slot root{nullptr, Reason::Incompatible};
    size_t row = 0;
    if (!bind_graph(*program_, package, interpret_root, root, validate, &row,
                    integer_graph, static_graph, byref_graph)) {
        root_ = root;
        return;
    }
    bool has_cross_field = false;
    if (static_graph && !validate_static_manifest(*program_, *static_layout_, digests, owners,
                                                  static_package->fields[row], static_package->inits[row],
                                                  static_package->types[row], has_cross_field)) {
        return;
    }
    if (byref_graph && !validate_byref_manifest(*program_, *byref_layout_,
                                                byref_package->function_params[row])) {
        return;
    }
    if (std::find(owners.begin(), owners.end(), nullptr) != owners.end() ||
        !validate_edges(*program_, slots, edges ? &(*edges)[row] : nullptr,
                        integer_graph, has_cross_field, byref_graph))
        return;
    root_ = root;
    for (size_t i = 1; i < helpers_.size(); ++i) {
        const auto* method = program_->functions[i].method;
        if (std::find(interpret_helpers.begin(), interpret_helpers.end(), method) != interpret_helpers.end()) {
            reasons_[i] = Reason::InterpreterRequested;
            continue;
        }
        if (static_graph && slots[i] == root_slot) {
            reasons_[i] = Reason::Missing;
            continue;
        }
        reasons_[i] = Reason::Missing;
        for (size_t h = 0; h < package.helpers.size(); ++h) {
            const auto& item = package.helpers[h];
            if (item.dependency != slots[i] || item.method.body.token != method->token) continue;
            if (reasons_[i] != Reason::Missing) {
                helpers_[i] = nullptr;
                reasons_[i] = Reason::Ambiguous;
                break;
            }
            const auto* helper_tags = byref_package ? &byref_package->helper_params[h] : nullptr;
            if (item.code && item.code->image == digests[slots[i]] &&
                item.method.entry == &item.code->method &&
                matches_helper(item.method, *program_, i, scope, byref_layout_, helper_tags)) {
                helpers_[i] = item.code->method.invoke;
                reasons_[i] = Reason::Compiled;
            } else {
                reasons_[i] = Reason::Incompatible;
            }
        }
    }
}

interp::Result MixedWidePlan::execute(const int32_t* args, uint32_t count, interp::Options options) noexcept {
    auto* trace = static_cast<Trace*>(this);
    if (options.user && options.user != trace) return {2, 0, nullptr, 0, "invalid bridge observer", 0};
    options.user = trace;
    return interp::WideDispatch::execute(*program_, args, count, options, root_.entry, helpers_,
                                         nullptr, static_layout_, nullptr, byref_layout_);
}

interp::Result MixedWidePlan::execute(const int32_t* args, uint32_t count, interp::StaticStore& store,
                                      interp::Options options) noexcept {
    auto* trace = static_cast<Trace*>(this);
    if (options.user && options.user != trace) return {2, 0, nullptr, 0, "invalid bridge observer", 0};
    options.user = trace;
    return interp::WideDispatch::execute(*program_, args, count, options, root_.entry, helpers_,
                                         nullptr, static_layout_, static_layout_ ? &store : nullptr,
                                         byref_layout_);
}

MixedWideTable::Route::Route(MixedWidePlan&& plan) : MixedWidePlan(std::move(plan)) {
    const auto* caller_image = program_->functions.empty() ? nullptr : program_->functions.front().image;
    for (size_t i = 1; i < program_->functions.size(); ++i) {
        const auto* owner = program_->functions[i].image;
        if (owner != caller_image &&
            std::find(dependencies.begin(), dependencies.end(), owner) == dependencies.end())
            dependencies.push_back(owner);
    }
    if (static_layout_) {
        for (const auto& type : static_layout_->types) {
            if (type.image != caller_image &&
                std::find(dependencies.begin(), dependencies.end(), type.image) == dependencies.end())
                dependencies.push_back(type.image);
        }
    }
    // Count native entries in the emitted functions, including first faults.
    // Interpreter entries have their own observer at the dispatch boundary.
    on_aot = [](Trace* base, uint32_t) noexcept {
        ++static_cast<Route*>(base)->counts.generated_roots;
    };
    on_helper_aot = [](MixedWidePlan* base, uint32_t) noexcept {
        ++static_cast<Route*>(base)->counts.generated_helpers;
    };
}

MixedWideTable::MixedWideTable(std::vector<MixedWidePlan> plans) {
    routes_.reserve(plans.size());
    for (auto& plan : plans) routes_.emplace_back(std::move(plan));
}

WideRun MixedWideTable::execute(const metadata::Image& caller, const metadata::Method& method,
                                const metadata::Image& dependency, const int32_t* args, uint32_t count,
                                uint64_t budget, uint32_t max_depth) noexcept {
    const auto* image = &dependency;
    return dispatch(caller, method, &image, 1, args, count, budget, max_depth);
}

WideRun MixedWideTable::execute(const metadata::Image& caller, const metadata::Method& method,
                                const std::vector<const metadata::Image*>& dependencies,
                                const int32_t* args, uint32_t count, uint64_t budget, uint32_t max_depth) noexcept {
    return dispatch(caller, method, dependencies.data(), dependencies.size(), args, count, budget, max_depth);
}

WideRun MixedWideTable::dispatch(const metadata::Image& caller, const metadata::Method& method,
                                 const metadata::Image* const* dependencies, size_t size,
                                 const int32_t* args, uint32_t count, uint64_t budget, uint32_t max_depth) noexcept {
    Route* selected = nullptr;
    for (auto& route : routes_) {
        const auto& functions = route.program_->functions;
        if (functions.empty() || (!route.static_layout_ && functions.size() < 2) ||
            functions.front().image != &caller || functions.front().method != &method ||
            route.dependencies.size() != size) continue;
        // Match a set of exact loads. Caller-supplied ordering cannot change
        // which dependency owns a generated helper.
        if (!std::all_of(route.dependencies.begin(), route.dependencies.end(), [&](const auto* owner) {
                return std::find(dependencies, dependencies + size, owner) != dependencies + size;
            })) continue;
        if (selected) return {{4, 0, nullptr, 0, "ambiguous mixed route", 0}, {}};
        selected = &route;
    }
    if (!selected) return {{4, 0, nullptr, 0, "missing mixed route", 0}, {}};
    auto& route = *selected;
    route.counts = {};
    interp::Options options;
    options.user = static_cast<Trace*>(&route);
    options.budget = budget;
    options.max_depth = max_depth;
    const auto observe = [](void* user, uint32_t depth) noexcept {
        auto& counts = static_cast<Route*>(static_cast<Trace*>(user))->counts;
        if (depth == 1) ++counts.interpreted_roots;
        else ++counts.interpreted_helpers;
    };
    const auto result = interp::WideDispatch::execute(
        *route.program_, args, count, options, route.root_.entry, route.helpers_, observe,
        route.static_layout_, route.static_layout_ ? &static_store_ : nullptr, route.byref_layout_);
    return {result, route.counts};
}

}  // namespace novaclr::aot
