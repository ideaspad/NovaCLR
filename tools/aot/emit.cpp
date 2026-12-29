#include "aot/bridge.h"
#include "base/sha256.h"
#include "metadata/type_spec.h"
#include "vm/managed_calls.h"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string_view>

namespace {

using namespace novaclr;
using ir::Op;

// Never paste untrusted metadata into a C++ identifier or string literal.
std::string quote(const std::string& value) {
    constexpr char digits[] = "0123456789abcdef";
    std::string result = "\"";
    for (const unsigned char byte : value) {
        result += "\\x";
        result += digits[byte >> 4];
        result += digits[byte & 15];
    }
    return result + "\"";
}

std::string reg(uint32_t index) {
    return "f.regs[" + std::to_string(index) + "]";
}

std::string jump_to(size_t pc, uint32_t target) {
    const auto jump = "goto L" + std::to_string(target) + ";";
    if (target > pc) {
        return jump;
    }
    // Poll only after charging the original instruction and taking its edge.
    return "{ if (auto s = f.backedge(" + std::to_string(pc) + ")) return s; " + jump + " }";
}

std::string statement(const ir::Function& function, size_t pc) {
    const auto& ins = function.code.at(pc);
    const std::string a = reg(ins.a);
    const std::string b = reg(ins.b);
    const std::string u = "static_cast<uint32_t>(" + a + ")";
    const std::string v = "static_cast<uint32_t>(" + b + ")";
    const std::string dst = reg(ins.dst) + " = ";
    const auto bits = [&](const std::string& expr) {
        return dst + "interp::signed_bits(" + expr + ");";
    };
    const auto branch = [&](const std::string& expr) {
        return "if (" + expr + ") " + jump_to(pc, ins.target);
    };
    if (ir::has_wide_operands(ins)) {
        const auto args = std::to_string(function.frame.stack_capacity) + "u, static_cast<ir::Op>(" +
                          std::to_string(static_cast<unsigned>(ins.op)) + "), " +
                          std::to_string(ins.immediate) + "u, " + std::to_string(ins.a) + "u, " +
                          std::to_string(ins.b) + "u";
        if (ins.op >= Op::BrFalse && ins.op <= Op::BltUn) {
            return branch("interp::wide_test(f.regs, " + args + ")");
        }
        return "if (auto s = interp::wide_integer(f, " + args + ", " + std::to_string(ins.dst) + "u)) return s;";
    }
    switch (ins.op) {
    case Op::Nop: return "";
    case Op::Const: return bits(std::to_string(ins.immediate) + "u");
    case Op::NativeSize: return dst + "static_cast<int32_t>(sizeof(void*));";
    case Op::WideConst:
        return bits(std::to_string(ins.immediate) + "u") + " " +
               reg(ins.dst + function.frame.stack_capacity) + " = interp::signed_bits(" +
               std::to_string(ins.target) + "u);";
    case Op::LoadWideLocal:
        return dst + a + "; " + reg(ins.dst + function.frame.stack_capacity) + " = " + b + ";";
    case Op::StoreWideLocal:
        return b + " = interp::local_high_word(f.regs, " + std::to_string(function.frame.stack_capacity) +
               "u, " + std::to_string(ins.a) + "u, static_cast<ir::Extension>(" +
               std::to_string(ins.immediate) + ")); " + dst + a + ";";
    case Op::Move: return dst + a + ";";
    case Op::Add: return bits(u + " + " + v);
    case Op::Sub: return bits(u + " - " + v);
    case Op::Mul: return bits(u + " * " + v);
    case Op::Checked: case Op::Convert:
        return std::string("if (auto s = interp::") +
               (ins.op == Op::Checked ? "checked" : "convert") + "(f, " +
               std::to_string(ins.immediate) + "u, " + a + ", " +
               (ins.op == Op::Checked ? b + ", " : "") + reg(ins.dst) + ")) return s;";
    case Op::Div: case Op::DivUn: case Op::Rem: case Op::RemUn:
        return "if (auto s = interp::divide(f, static_cast<ir::Op>(" +
               std::to_string(static_cast<unsigned>(ins.op)) + "), " + a + ", " +
               b + ", " + reg(ins.dst) + ")) return s;";
    case Op::And: return bits(u + " & " + v);
    case Op::Or: return bits(u + " | " + v);
    case Op::Xor: return bits(u + " ^ " + v);
    case Op::Shl: return bits(u + " << (" + v + " & 31u)");
    case Op::Shr: return dst + "interp::shift_right(" + a + ", " + v + ");";
    case Op::ShrUn: return bits(u + " >> (" + v + " & 31u)");
    case Op::Neg: return bits("0u - " + u);
    case Op::Not: return bits("~" + u);
    case Op::Ceq: return dst + a + " == " + b + ";";
    case Op::Cgt: return dst + a + " > " + b + ";";
    case Op::CgtUn: return dst + u + " > " + v + ";";
    case Op::Clt: return dst + a + " < " + b + ";";
    case Op::CltUn: return dst + u + " < " + v + ";";
    case Op::Br: return jump_to(pc, ins.target);
    case Op::BrFalse: return branch("!" + a);
    case Op::BrTrue: return branch(a);
    case Op::Beq: return branch(a + " == " + b);
    case Op::Bge: return branch(a + " >= " + b);
    case Op::Bgt: return branch(a + " > " + b);
    case Op::Ble: return branch(a + " <= " + b);
    case Op::Blt: return branch(a + " < " + b);
    case Op::BneUn: return branch(u + " != " + v);
    case Op::BgeUn: return branch(u + " >= " + v);
    case Op::BgtUn: return branch(u + " > " + v);
    case Op::BleUn: return branch(u + " <= " + v);
    case Op::BltUn: return branch(u + " < " + v);
    case Op::Switch: {
        const auto& table = function.switches.at(ins.target);
        if (table.empty()) {
            return "";  // Still charged a step. Every selector falls through.
        }
        std::string dispatch = "switch (" + u + ") {\n";
        for (size_t i = 0; i < table.size(); ++i) {
            dispatch += "    case " + std::to_string(i) + "u: " + jump_to(pc, table[i]) + "\n";
        }
        return dispatch + "    default: break;\n    }";
    }
    case Op::Call: return "if (auto s = f.call(" + std::to_string(pc) + ")) return s;";
    case Op::Intrinsic: return "if (auto s = f.intrinsic(" + std::to_string(pc) + ")) return s;";
    case Op::LoadStatic:
    case Op::StoreStatic:
        return "if (auto s = f.static_field(" + std::to_string(pc) + ")) return s;";
    case Op::LoadLocalAddr:
        return "if (auto s = f.addr_local(" + std::to_string(pc) + ")) return s;";
    case Op::LoadStaticAddr:
        return "if (auto s = f.addr_static(" + std::to_string(pc) + ")) return s;";
    case Op::LoadIndirect:
        return "if (auto s = f.load_ind(" + std::to_string(pc) + ")) return s;";
    case Op::StoreIndirect:
        return "if (auto s = f.store_ind(" + std::to_string(pc) + ")) return s;";
    case Op::Ret:
        if (function.frame.returns_void()) {
            return "return 0;";
        }
        if (function.returns_pair()) {
            return "high = " + reg(ins.a + function.frame.stack_capacity) +
                   "; f.value = " + a + ";\n    return 0;";
        }
        if (ins.immediate) {
            return "return interp::convert(f, " + std::to_string(ins.immediate) + "u, " +
                   a + ", f.value);";
        }
        return "f.value = " + a + ";\n    return 0;";
    }
    throw ir::Error{5, function.method->token, ins.il_offset, "unsupported AOT operation"};
}

void emit_entry(std::ostream& out, const ir::Function& function, bool helper = false,
                const std::string& suffix = {}) {
    const uint32_t token = function.method->token;
    if (helper) {
        out << "static int32_t helper_" << token << suffix << "(interp::Frame& f, int32_t&"
            << (function.returns_pair() ? " high" : "") << ") {\n"
            << "    auto* trace = static_cast<MixedWidePlan*>(static_cast<Trace*>(f.user));\n"
            << "    if (trace && trace->on_helper_aot) trace->on_helper_aot(trace, " << token << ");\n";
    } else {
        out << "static int32_t entry_" << token << "(interp::Frame& f) {\n"
            << "    auto* trace = static_cast<Trace*>(f.user);\n"
            << "    if (trace && trace->on_aot) trace->on_aot(trace, " << token << ");\n";
    }
    std::set<uint32_t> labels;
    for (const auto& ins : function.code) {
        if (ins.op >= Op::Br && ins.op <= Op::BltUn) {
            labels.insert(ins.target);
        } else if (ins.op == Op::Switch) {
            const auto& table = function.switches.at(ins.target);
            labels.insert(table.begin(), table.end());
        }
    }
    for (const auto& block : function.blocks) {
        for (uint32_t pc = block.begin; pc < block.end; ++pc) {
            const auto& ins = function.code.at(pc);
            if (labels.count(pc)) {
                out << "L" << pc << ":\n";
            }
            out << "    if (!f.step(" << ins.il_offset << ")) return 7;\n";
            const auto line = statement(function, pc);
            if (!line.empty()) {
                out << "    " << line << '\n';
            }
        }
    }
    out << "}\n\n";
}

void emit_method(std::ostream& out, const ir::Function& function, bool helper = false) {
    const auto& method = *function.method;
    out << "        {" << method.token << ", " << quote(method.type) << ", "
        << quote(method.name) << ", " << quote(method.signature) << ", "
        << function.frame.argument_count << ", " << function.frame.register_count() << ", {\n";
    for (const auto& ins : function.code) {
        const bool transient = helper &&
            (ins.op == Op::Call || ins.op == Op::LoadStatic || ins.op == Op::StoreStatic ||
             ins.op == Op::LoadStaticAddr);
        const auto target_val = transient ? ins.immediate : ins.target;
        out << "            {static_cast<ir::Op>(" << static_cast<unsigned>(ins.op)
            << "), " << ins.il_offset << ", " << ins.dst << ", " << ins.a << ", "
            << ins.b << ", " << target_val << (target_val > 0x7fffffffu ? "u, " : ", ")
            << ins.immediate << "u},\n";
    }
    out << "        }, ";
    if (helper) out << "nullptr";
    else out << "entry_" << method.token;
    if (!function.switches.empty()) {
        out << ", {\n";
        for (const auto& table : function.switches) {
            out << "            {";
            for (const auto target : table) {
                out << target << "u, ";
            }
            out << "},\n";
        }
        out << "        }";
    }
    out << "},\n";
}

void verify_frames(const metadata::Image& image, const ir::Program& program, size_t roots,
                   const std::vector<const metadata::Image*>& dependencies = {},
                   bool static_graph = false) {
    // Validate all reachable frames, including callees that will interpret.
    // An incompatible graph must not truncate an existing generated file.
    for (size_t i = 0; i < program.functions.size(); ++i) {
        const auto& function = program.functions[i];
        if (!dependencies.empty() && i >= roots) {
            const bool valid_owner =
                std::find(dependencies.begin(), dependencies.end(), function.image) != dependencies.end() ||
                (static_graph && function.image == &image);
            if (!program.linked || !program.owns_frame(i) || !ir::is_valid_frame(function) || !valid_owner)
                throw ir::Error{5, 0, 0, "invalid wide dependency frame"};
            continue;
        }
        // A local wide helper has no AOT entry or direct edge. The generated
        // caller invokes Frame::call, which transfers both words and returns
        // through the checked interpreter boundary.
        const bool interpreted = i >= roots && !program.linked && function.image == &image &&
            program.owns_frame(i) && function.wide_signature() && ir::is_valid_frame(function) &&
            function.initializer == UINT32_MAX && function.module_initializer == UINT32_MAX;
        const bool static_root_ok = static_graph && i < roots && program.linked &&
            program.owns_frame(i) && ir::is_valid_frame(function) && function.method->supported &&
            function.frame.uniform.kind == ir::stack::Kind::I32 &&
            function.frame.result.kind == ir::stack::Kind::I32 &&
            !function.generic_arity && !function.initializer_body && !function.bootstrap;
        if (!interpreted && !static_root_ok && !aot::supports_frame(function)) {
            throw ir::Error{5, function.method ? function.method->token : 0u, 0,
                            "unsupported AOT frame"};
        }
    }
}

void emit(const metadata::Image& image, const std::vector<const ir::Function*>& roots,
          const char* path, bool wasm, const std::vector<vm::WideBridge>& bridges = {},
          const std::vector<const ir::Function*>& helpers = {},
          const std::vector<const metadata::Image*>& dependencies = {},
          ir::IntegerScope scope = ir::IntegerScope::DirectWide,
          const std::vector<const ir::ByRefFunctionSig*>& helper_sigs = {}) {
    const bool byref_graph = scope == ir::IntegerScope::ByRefGraph;
    const bool static_graph = byref_graph || scope == ir::IntegerScope::StaticGraph;
    const bool float_graph = scope == ir::IntegerScope::FloatGraph;
    const bool integer_graph = static_graph || float_graph || scope == ir::IntegerScope::MixedInteger;
    const bool chain = scope != ir::IntegerScope::DirectWide;
    const bool linked = !bridges.empty();
    const bool group = dependencies.size() > 1;
    const auto slot = [&](const metadata::Image* owner) {
        if (static_graph && owner == &image) return static_cast<ptrdiff_t>(dependencies.size());
        return std::find(dependencies.begin(), dependencies.end(), owner) - dependencies.begin();
    };
    const auto suffix = [&](const metadata::Image* owner) {
        return group ? "_d" + std::to_string(slot(owner)) : std::string{};
    };
    std::vector<std::array<uint8_t, 32>> digests;
    if (group) {
        for (const auto* owner : dependencies)
            digests.push_back(base::sha256(owner->bytes.data(), owner->bytes.size()));
    }
    std::ofstream out;
    out.exceptions(std::ios::badbit | std::ios::failbit);
    out.open(path, std::ios::binary);
    out << "// Generated by novaclr_aotc v2, unoptimized verified IR.\n"
        << "#include \"aot/bridge.h\"\n#include \"interp/arithmetic.h\"\n#include \"interp/wide.h\"\n\n"
        << (linked ? "#include <utility>\n\n" : "")
        << "namespace novaclr::aot {\n\n";
    for (const auto* root : roots) emit_entry(out, *root);
    for (size_t i = 0; i < digests.size(); ++i) {
        out << "static constexpr std::array<uint8_t, 32> dependency_" << i << "{{";
        for (auto byte : digests[i]) out << static_cast<unsigned>(byte) << ", ";
        out << "}};\n";
    }
    for (const auto* helper : helpers) {
        const auto token = helper->method->token;
        const auto name = std::to_string(token) + suffix(helper->image);
        emit_entry(out, *helper, true, suffix(helper->image));
        if (group)
            out << "static const WideGroupCode code_" << name << "{dependency_" << slot(helper->image) << ", ";
        else
            out << "static const WideCode code_" << name;
        out << "{" << token << "u, helper_" << name << (group ? "}};\n\n" : "};\n\n");
    }
    // One aggregate initializer for every root keeps the entire method
    // table and all temporary instruction arrays on the stack at once.
    // Complete each insertion before constructing the following method.
    out << (byref_graph ? "const ByRefGraphPackage& generated_byref_graph() {\n"
                          "    static const ByRefGraphPackage package = [] {\n"
                  : static_graph ? "const StaticGraphPackage& generated_static_graph() {\n"
                                   "    static const StaticGraphPackage package = [] {\n"
                  : float_graph ? "const FloatGraphPackage& generated_float_graph() {\n"
                                  "    static const FloatGraphPackage package = [] {\n"
                  : integer_graph ? "const IntegerGraphPackage& generated_integer_graph() {\n"
                                    "    static const IntegerGraphPackage package = [] {\n"
                  : chain ? "const WideChainPackage& generated_chain() {\n    static const WideChainPackage package = [] {\n"
                 : group ? "const WideGroupPackage& generated_group() {\n"
                           "    static const WideGroupPackage package = [] {\n"
                 : !helpers.empty() ? "const MixedWidePackage& generated_mixed() {\n"
                              "    static const MixedWidePackage package = [] {\n"
                   : linked ? "const WidePackage& generated_wide() {\n    static const WidePackage package = [] {\n"
                   : "const Package& generated() {\n    static const Package package = [] {\n")
        << "        Package result{{";
    for (auto byte : base::sha256(image.bytes.data(), image.bytes.size())) {
        out << static_cast<unsigned>(byte) << ", ";
    }
    out << "}, \"" << (wasm ? "wasm32-emscripten" : aot::target_name()) << "\", "
        << (wasm ? 32 : sizeof(void*) * 8) << ", 1, " << aot::scalar_ir_version << ", 1, 1, {}, true};\n"
        << "        result.methods.reserve(" << roots.size() << ");\n";
    for (const auto* root : roots) {
        out << "        result.methods.insert(result.methods.end(), {\n";
        emit_method(out, *root);
        out << "        });\n";
    }
    if (group) {
        out << "        WideGroupPackage mixed{std::move(result), "
            << (byref_graph ? aot::byref_graph_version
                : static_graph ? aot::static_graph_version : float_graph ? aot::float_graph_version
                : integer_graph ? aot::integer_graph_version
                : chain ? aot::wide_chain_version : aot::wide_group_version)
            << ", {";
        for (size_t i = 0; i < digests.size(); ++i) out << "dependency_" << i << ", ";
        out << "}, {}, {}};\n";
        for (const auto& bridge : bridges) {
            const auto& functions = bridge.program().functions;
            out << "        mixed.bindings.push_back({";
            for (size_t i = 1; i < functions.size(); ++i)
                out << "{" << slot(functions[i].image) << "u, " << functions[i].method->token << "u}, ";
            out << "});\n";
        }
    } else if (linked) {
        const auto& bytes = bridges.front().program().functions.at(1).image->bytes;
        out << "        WidePackage bound{std::move(result), {";
        for (auto byte : base::sha256(bytes.data(), bytes.size())) out << static_cast<unsigned>(byte) << ", ";
        out << "}, " << aot::wide_bridge_version << ", {}};\n";
        for (const auto& bridge : bridges) {
            const auto& graph = bridge.program();
            out << "        bound.bindings.push_back({";
            for (size_t i = 1; i < graph.functions.size(); ++i)
                out << graph.functions[i].method->token << "u, ";
            out << "});\n";
        }
    }
    if (!helpers.empty()) {
        if (!group)
            out << "        MixedWidePackage mixed{std::move(bound), " << aot::wide_helper_version << ", {}};\n";
        out << "        mixed.helpers.reserve(" << helpers.size() << ");\n";
        for (size_t h = 0; h < helpers.size(); ++h) {
            const auto* helper = helpers[h];
            const auto name = std::to_string(helper->method->token) + suffix(helper->image);
            out << "        mixed.helpers.push_back({";
            if (group) out << slot(helper->image) << "u, &code_" << name << ", {";
            out << "\n";
            emit_method(out, *helper, true);
            if (byref_graph) {
                const auto& bsig = *helper_sigs.at(h);
                out << "        " << helper->frame.stack_capacity << "u, " << helper->high_words() << "u, {";
                for (const auto& s : bsig.slots) out << static_cast<unsigned>(s.element_type) << ", ";
                out << "}, &code_" << name << ".method}});\n";
            } else if (static_graph && (helper->initializer_body || helper->bootstrap)) {
                out << "        " << helper->frame.stack_capacity << "u, " << helper->high_words() << "u, {"
                    << static_cast<unsigned>(metadata::ElementType::Void)
                    << ", }, &code_" << name << ".method}});\n";
            } else {
                const auto sig = helper->integer_signature();
                out << "        " << helper->frame.stack_capacity << "u, " << helper->high_words() << "u, {";
                for (uint32_t i = 0; i <= sig.parameter_count; ++i) out << static_cast<unsigned>(sig.slots[i]) << ", ";
                out << "}, &code_" << name << (group ? ".method}});\n" : "});\n");
            }
        }
    }
    if (chain) {
        // An emitted helper may be shared by roots with different graph
        // indices. Store every cross-image edge in the owning root's row.
        out << "        "
            << (static_graph ? "StaticGraphPackage" : float_graph ? "FloatGraphPackage"
                : integer_graph ? "IntegerGraphPackage" : "WideChainPackage")
            << " chain{std::move(mixed), {}"
            << (static_graph ? ", {}, {}, {}" : "") << "};\n";
        for (const auto& bridge : bridges) {
            const auto& functions = bridge.program().functions;
            out << "        chain.edges.push_back({\n";
            for (size_t i = integer_graph ? 0 : 1; i < functions.size(); ++i) {
                const auto& fn = functions[i];
                for (size_t pc = 0; pc < fn.code.size(); ++pc) {
                    const auto& ins = fn.code[pc];
                    if (ins.op != Op::Call) continue;
                    const auto& target = functions.at(ins.target);
                    if (fn.image == target.image) continue;
                    out << "            {" << i << "u, " << pc << "u, " << ins.immediate << "u, {"
                        << slot(target.image) << "u, " << target.method->token << "u}},\n";
                }
            }
            out << "        });\n";
            if (static_graph) {
                const auto& layout = *bridge.static_layout();
                out << "        chain.fields.push_back({\n";
                for (size_t i = 0; i < functions.size(); ++i) {
                    const auto& fn = functions[i];
                    for (size_t pc = 0; pc < fn.code.size(); ++pc) {
                        const auto& ins = fn.code[pc];
                        if (ins.op != Op::LoadStatic && ins.op != Op::StoreStatic &&
                            ins.op != Op::LoadStaticAddr) continue;
                        const auto& f = layout.fields.at(ins.target);
                        const auto& t = layout.types.at(f.type_index);
                        out << "            {" << i << "u, " << pc << "u, " << ins.immediate << "u, "
                            << slot(t.image) << "u, " << t.type_token << "u, " << f.field_token << "u, "
                            << static_cast<unsigned>(f.element_type) << ", "
                            << (ins.op == Op::StoreStatic ? "true" : "false") << ", "
                            << (f.init_only ? "true" : "false") << "},\n";
                    }
                }
                out << "        });\n";
                out << "        chain.inits.push_back({\n";
                for (size_t i = 0; i < functions.size(); ++i) {
                    const auto& fn = functions[i];
                    if (fn.initializer == UINT32_MAX && fn.module_initializer == UINT32_MAX) continue;
                    const bool bfi = fn.initializer != UINT32_MAX &&
                        layout.types.at(layout.function_type.at(i)).before_field_init;
                    out << "            {" << i << "u, " << fn.initializer << "u, "
                        << fn.module_initializer << "u, " << (bfi ? "true" : "false") << "},\n";
                }
                out << "        });\n";
                out << "        chain.types.push_back({\n";
                for (const auto& t : layout.types) {
                    out << "            {" << slot(t.image) << "u, " << t.type_token << "u, "
                        << t.cctor_function << "u, " << t.module_cctor_type << "u, "
                        << (t.before_field_init ? "true" : "false") << ", " << t.word_count << "u},\n";
                }
                out << "        });\n";
            }
        }
        if (byref_graph) {
            out << "        ByRefGraphPackage byref{std::move(chain), {}, {}};\n";
            out << "        byref.helper_params.reserve(" << helper_sigs.size() << ");\n";
            for (const auto* bsig : helper_sigs) {
                out << "        byref.helper_params.push_back({";
                for (const auto& s : bsig->slots) {
                    out << "{" << static_cast<unsigned>(s.element_type) << ", "
                        << (s.byref ? "true" : "false") << ", "
                        << (s.read_only ? "true" : "false") << ", "
                        << (s.out_param ? "true" : "false") << "}, ";
                }
                out << "});\n";
            }
            for (const auto& bridge : bridges) {
                const auto& blayout = *bridge.byref_layout();
                out << "        byref.function_params.push_back({\n";
                for (const auto& fsig : blayout.functions) {
                    out << "            {";
                    for (const auto& s : fsig.slots) {
                        out << "{" << static_cast<unsigned>(s.element_type) << ", "
                            << (s.byref ? "true" : "false") << ", "
                            << (s.read_only ? "true" : "false") << ", "
                            << (s.out_param ? "true" : "false") << "}, ";
                    }
                    out << "},\n";
                }
                out << "        });\n";
            }
        }
    }
    out << "        return "
        << (byref_graph ? "byref" : chain ? "chain" : group || !helpers.empty() ? "mixed" : linked ? "bound" : "result")
        << ";\n    }();\n    return package;\n}\n\n}  // namespace novaclr::aot\n";
    out.close();
}

std::set<uint32_t> parse_tokens(int argc, char* argv[], int first) {
    std::set<uint32_t> requested;
    for (int i = first; i < argc; ++i) {
        const std::string_view token(argv[i]);
        uint32_t value = 0;
        const auto end = token.data() + token.size();
        const auto parsed = std::from_chars(token.data(), end, value, 16);
        if (parsed.ec != std::errc{} || parsed.ptr != end || !requested.insert(value).second) {
            throw std::runtime_error("expected distinct hexadecimal MethodDef tokens");
        }
    }
    return requested;
}

metadata::Image read_image(const char* path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const auto size = input.tellg();
    if (size <= 0 || size > 64 * 1024 * 1024) {
        throw std::runtime_error("missing, empty or oversized DLL");
    }
    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    if (!input.seekg(0).read(reinterpret_cast<char*>(bytes.data()), size)) {
        throw std::runtime_error("truncated DLL");
    }
    return metadata::parse_image(bytes.data(), bytes.size());
}

struct DependencyInput {
    metadata::Image image;
    std::set<uint32_t> helpers;
};

std::vector<DependencyInput> read_group(int argc, char* argv[], int split) {
    std::vector<DependencyInput> result;
    while (split < argc) {
        if (split + 1 == argc || std::string_view(argv[split + 1]) == "--dependency")
            throw std::runtime_error("missing dependency path");
        if (result.size() >= 127) throw ir::Error{7, 0, 0, "wide bridge dependency limit"};
        int next = split + 2;
        while (next < argc && std::string_view(argv[next]) != "--dependency") ++next;
        result.push_back({read_image(argv[split + 1]), parse_tokens(next, argv, split + 2)});
        split = next;
    }
    if (result.size() < 2) throw ir::Error{5, 0, 0, "expected multiple direct dependencies"};
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) {
        return a.image.assembly_identity < b.image.assembly_identity;
    });
    return result;
}

}  // namespace

int main(int argc, char* argv[]) try {
    const bool chain = argc > 4 && std::string_view(argv[4]) == "--wide-chain";
    const bool byref_graph = argc > 4 && std::string_view(argv[4]) == "--byref-graph";
    const bool static_graph = byref_graph || (argc > 4 && std::string_view(argv[4]) == "--static-graph");
    const bool float_graph = argc > 4 && std::string_view(argv[4]) == "--float-graph";
    const bool integer_graph = static_graph || float_graph || (argc > 4 && std::string_view(argv[4]) == "--integer-graph");
    const bool group = integer_graph || chain || (argc > 4 && std::string_view(argv[4]) == "--wide-group");
    const bool linked = group || (argc > 4 && std::string_view(argv[4]) == "--wide-bridge");
    const int first = group ? 5 : linked ? 6 : 4;
    int split = argc;
    for (int i = first; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--wide-callbacks" || arg == "--wide-helpers" || arg == "--dependency") {
            split = i;
            break;
        }
    }
    const bool extra = split < argc;
    const bool helpers = extra && std::string_view(argv[split]) == "--wide-helpers";
    const bool section = extra && std::string_view(argv[split]) == "--dependency";
    if (argc < 4 || (linked && argc < 7) || group != section ||
        (extra && ((!group && helpers != linked) || split == first || split + 1 == argc)) ||
        (std::string_view(argv[3]) != "native" && std::string_view(argv[3]) != "wasm32")) {
        std::cerr << "usage: novaclr_aotc input.dll output.cpp native|wasm32 [06000001 ...]\n"
                  << "   or: novaclr_aotc input.dll output.cpp native|wasm32 06000001 [...] "
                     "--wide-callbacks 06000003 [...]\n"
                  << "   or: novaclr_aotc input.dll output.cpp native|wasm32 "
                     "--wide-bridge dependency.dll 06000001 [...] [--wide-helpers 06000003 ...]\n"
                  << "   or: novaclr_aotc input.dll output.cpp native|wasm32 "
                     "--wide-group|--wide-chain|--integer-graph|--float-graph|--static-graph|--byref-graph 06000001 [...] "
                     "--dependency a.dll [06000003 ...] --dependency b.dll [06000003 ...] [...]\n";
        return 2;
    }
    const bool wasm = std::string_view(argv[3]) == "wasm32";
    if (!wasm && !*aot::target_name()) {
        throw std::runtime_error("unknown native target");
    }
    const auto image = read_image(argv[1]);
    auto requested = parse_tokens(split, argv, first);
    std::vector<const metadata::Method*> entries;
    for (const auto& method : image.methods) {
        // Keep the default root set restricted to ABI-visible methods.
        // Internal narrow helpers require explicit MethodDef selection.
        if ((argc == 4 && method.supported) ||
            (argc > 4 && (method.supported || (!linked && method.narrow_scalar)) && requested.erase(method.token))) {
            entries.push_back(&method);
        }
    }
    if (entries.empty() || !requested.empty()) {
        throw std::runtime_error("missing or unsupported AOT entry");
    }
    std::vector<const ir::Function*> roots;
    std::vector<const ir::Function*> native_helpers;
    if (linked) {
        std::vector<DependencyInput> inputs;
        if (group) inputs = read_group(argc, argv, split);
        else inputs.push_back({read_image(argv[5]), helpers ? parse_tokens(argc, argv, split + 1)
                                                            : std::set<uint32_t>{}});
        std::vector<const metadata::Image*> dependencies;
        for (const auto& input : inputs) dependencies.push_back(&input.image);
        auto scope = dependencies;
        scope.push_back(&image);
        vm::ManagedCalls calls(scope);
        std::vector<vm::WideBridge> bridges;
        // Each root is compiled in its own index. Charge shared helpers
        // repeatedly to keep retained graphs within the scalar IL budget.
        size_t remaining = 1024 * 1024;
        bridges.reserve(entries.size());
        for (const auto* entry : entries) {
            bridges.push_back(byref_graph ? calls.compile_byref_graph(image, *entry, dependencies)
                            : static_graph ? calls.compile_static_graph(image, *entry, dependencies)
                            : float_graph ? calls.compile_float_graph(image, *entry, dependencies)
                            : integer_graph ? calls.compile_integer_graph(image, *entry, dependencies)
                            : chain ? calls.compile_wide_chain(image, *entry, dependencies)
                            : group ? calls.compile_wide_group(image, *entry, dependencies)
                                    : calls.compile_wide_bridge(image, *entry));
            const auto& graph = bridges.back().program();
            verify_frames(image, graph, 1, dependencies, static_graph);
            for (const auto& fn : graph.functions) {
                if (fn.method->il_size > remaining)
                    throw ir::Error{7, entry->token, 0, "wide bridge package IL limit"};
                remaining -= fn.method->il_size;
            }
            roots.push_back(&graph.functions.front());
        }
        std::vector<const ir::ByRefFunctionSig*> helper_sigs;
        for (auto& input : inputs) {
            // Equal tokens from another dependency cannot authorize this
            // body. An explicit token also cannot create a new graph root.
            auto& selected = input.helpers;
            if (selected.empty()) continue;
            for (const auto& bridge : bridges) {
                const auto& graph = bridge.program();
                for (size_t i = 1; i < graph.functions.size(); ++i) {
                    const auto& fn = graph.functions[i];
                    const bool eligible = byref_graph
                        ? (bridge.byref_layout() && !bridge.byref_layout()->functions.at(i).slots.empty())
                        : static_graph
                        ? (fn.integer_signature() || fn.initializer_body || fn.bootstrap)
                        : (integer_graph ? static_cast<bool>(fn.integer_signature())
                                         : static_cast<bool>(fn.wide_signature()));
                    if (fn.image == &input.image && eligible && selected.erase(fn.method->token)) {
                        native_helpers.push_back(&fn);
                        if (byref_graph) helper_sigs.push_back(&bridge.byref_layout()->functions.at(i));
                    }
                }
            }
            if (!selected.empty())
                throw ir::Error{5, *selected.begin(), 0, "expected reachable wide dependency helpers"};
        }
        const auto policy = byref_graph ? ir::IntegerScope::ByRefGraph
                         : static_graph ? ir::IntegerScope::StaticGraph
                         : float_graph ? ir::IntegerScope::FloatGraph
                         : integer_graph ? ir::IntegerScope::MixedInteger
                         : chain ? ir::IntegerScope::ChainedWide : ir::IntegerScope::DirectWide;
        emit(image, roots, argv[2], wasm, bridges, native_helpers, dependencies, policy, helper_sigs);
    } else {
        const auto program = ir::compile(image, entries, ir::Optimization::None);
        verify_frames(image, program, entries.size());
        for (size_t i = 0; i < entries.size(); ++i) roots.push_back(&program.functions.at(i));
        if (extra) {
            // Do not add callback tokens to the compiler's roots. They
            // must be reached by the verified graph built above.
            const auto selected = parse_tokens(argc, argv, split + 1);
            const std::vector<uint32_t> tokens(selected.begin(), selected.end());
            for (const auto index : ir::wide_callback_indices(image, program, entries.size(), tokens))
                roots.push_back(&program.functions.at(index));
        }
        emit(image, roots, argv[2], wasm);
    }
    std::cout << "AOT generated " << roots.size()
              << (byref_graph ? " verified byref roots\n"
                  : static_graph ? " verified static roots\n"
                  : float_graph ? " verified float roots\n"
                  : integer_graph ? " verified integer roots\n"
                  : linked ? " verified wide bridge roots\n" : " verified scalar entries\n");
    if (helpers || group)
        std::cout << "AOT generated " << native_helpers.size()
                  << (byref_graph ? " verified byref helpers\n"
                      : static_graph ? " verified static helpers\n"
                      : float_graph ? " verified float helpers\n"
                      : integer_graph ? " verified integer helpers\n" : " verified wide helpers\n");
    return 0;
} catch (const metadata::ParseError& error) {
    std::cerr << "metadata at file offset " << error.offset << ": " << error.reason << '\n';
    return error.status;
} catch (const ir::Error& error) {
    std::cerr << "method " << error.token << " IL offset " << error.il_offset << ": "
              << error.reason << '\n';
    return error.status;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
