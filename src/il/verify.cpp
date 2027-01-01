#include "verify.h"

#include "il/borrow.h"
#include "il/decode.h"
#include "il/eh_verify.h"
#include "il/facts.h"
#include "il/transfer.h"
#include "il/write_summary.h"

#include <algorithm>
#include <cstdint>
#include <deque>
#include <optional>
#include <utility>
#include <vector>

namespace novaclr::il {
namespace {

using ir::Op;
using ir::Fact;
using ir::FactKind;
using ir::Kind;
using ir::ManagedOp;
using ir::ValueType;
using Index = std::uint32_t;
using Word = std::uint64_t;

constexpr Index absent = UINT32_MAX;
constexpr Index max_assignment_words = 1u << 20;
constexpr Index max_analysis_work = 1u << 24;

[[noreturn]] void reject(Error code, const char* reason, Index offset) {
    throw Failure{code, reason, unknown_offset, offset};
}

// Static calls and fields acquire their plan identity only after a block
// proves reachable. Layout and invocation still use the same scalar rules.
struct Rule {
    Op op;
    Index pop, push;
    bool branches = false;
    Index symbol = 0;
    bool bound = false;
    ManagedOp managed = ManagedOp::Copy;
    ValueType result{};
    bool clear_stack = false;
};

bool is_return(Op op) {
    return op == Op::Ret || op == Op::RetVoid;
}

bool needs_binding(Op op) {
    return op == Op::Call || op == Op::LoadStatic || op == Op::StoreStatic;
}

void resolve(Rule& rule, const Decoded& ins, const VerifyInput& input) {
    // Only invoked with a binder. It proves eligibility and assigns an id
    // but does not run constructors or prepare the callee recursively here.
    Binding binding;
    try {
        binding = input.bind(input.context, rule.op, ins.operand, ins.il_offset);
    } catch (Failure& failure) {
        if (failure.il_offset == unknown_offset) {
            failure.il_offset = ins.il_offset;
        }
        throw;
    }
    if (rule.op == Op::Call) {
        if (binding.argument_count > UINT16_MAX) {
            reject(Error::LimitExceeded, "Static call parameter limit exceeded", ins.il_offset);
        }
        rule.pop = binding.argument_count;
        rule.push = binding.returns_value ? 1 : 0;
    }
    rule.symbol = binding.id;
    rule.bound = true;
}

Rule classify(const Decoded& ins, const VerifyInput& input) {
    for (const auto& prefix : ins.prefixes) {
        if (prefix.code == Code::No) {
            // FE 19 is an optional, unverifiable ECMA hint. The supported
            // CoreCLR profile reserves this encoding. Never remove a guard.
            reject(Error::Unsupported, "no. is outside the .NET 10 execution profile", ins.il_offset);
        }
        if (prefix.code == Code::Tail && (ins.code != Code::Call || ins.prefixes.size() != 1)) {
            reject(Error::Unsupported, "tail. requires a direct managed call", ins.il_offset);
        }
    }
    if (!ins.prefixes.empty() && !input.managed) {
        reject(Error::Unsupported, "CIL prefix outside scalar subset", ins.il_offset);
    }
    const auto code = ins.code;
    if ((code == Code::Ldarg || code == Code::Starg || code == Code::Ldarga) &&
        ins.operand >= input.argument_count) {
        reject(Error::BadImage, "Argument index out of range", ins.il_offset);
    }
    if ((code == Code::Ldloc || code == Code::Stloc || code == Code::Ldloca) &&
        ins.operand >= input.local_count) {
        reject(Error::BadImage, "Local index out of range", ins.il_offset);
    }
    if (input.managed) {
        if (code == Code::Leave) {
            return {Op::Managed, 0, 0, true};
        }
        if (code == Code::ConvI || code == Code::ConvU || code == Code::ConvI8 || code == Code::ConvU8 ||
            code == Code::ConvR4 || code == Code::ConvR8) {
            return {Op::Nop, 1, 1};
        }
    }
    switch (code) {
    case Code::Nop: return {Op::Nop, 0, 0};
    case Code::LdcI4: return {Op::ConstI32, 0, 1};
    case Code::Ldarg:
    case Code::Ldloc: return {Op::Move, 0, 1};
    case Code::Starg:
    case Code::Stloc: return {Op::Move, 1, 0};
    case Code::Dup: return {Op::Move, 1, 2};
    case Code::Pop: return {Op::Nop, 1, 0};
    case Code::ConvI4:
    case Code::ConvU4: return {Op::Nop, 1, 1};
    case Code::Add: return {Op::Add, 2, 1};
    case Code::Sub: return {Op::Sub, 2, 1};
    case Code::Mul: return {Op::Mul, 2, 1};
    case Code::And: return {Op::And, 2, 1};
    case Code::Or: return {Op::Or, 2, 1};
    case Code::Xor: return {Op::Xor, 2, 1};
    case Code::Shl: return {Op::Shl, 2, 1};
    case Code::Shr: return {Op::Shr, 2, 1};
    case Code::ShrUn: return {Op::ShrUn, 2, 1};
    case Code::Neg: return {Op::Neg, 1, 1};
    case Code::Not: return {Op::Not, 1, 1};
    case Code::Ceq: return {Op::Ceq, 2, 1};
    case Code::Cgt: return {Op::Cgt, 2, 1};
    case Code::CgtUn: return {Op::CgtUn, 2, 1};
    case Code::Clt: return {Op::Clt, 2, 1};
    case Code::CltUn: return {Op::CltUn, 2, 1};
    case Code::Br: return {Op::Br, 0, 0, true};
    case Code::Brtrue: return {Op::Brtrue, 1, 0, true};
    case Code::Brfalse: return {Op::Brfalse, 1, 0, true};
    case Code::Beq: return {Op::Beq, 2, 0, true};
    case Code::BneUn: return {Op::BneUn, 2, 0, true};
    case Code::Bge: return {Op::Bge, 2, 0, true};
    case Code::BgeUn: return {Op::BgeUn, 2, 0, true};
    case Code::Bgt: return {Op::Bgt, 2, 0, true};
    case Code::BgtUn: return {Op::BgtUn, 2, 0, true};
    case Code::Ble: return {Op::Ble, 2, 0, true};
    case Code::BleUn: return {Op::BleUn, 2, 0, true};
    case Code::Blt: return {Op::Blt, 2, 0, true};
    case Code::BltUn: return {Op::BltUn, 2, 0, true};
    case Code::Call: return {Op::Call, 0, 0};
    case Code::Ldsfld: return {Op::LoadStatic, 0, 1};
    case Code::Stsfld: return {Op::StoreStatic, 1, 0};
    case Code::Ret: return input.returns_value ? Rule{Op::Ret, 1, 0} : Rule{Op::RetVoid, 0, 0};
    default:
        if (input.managed) {
            // A reachable instruction must be classified by typed transfer.
            return {Op::Managed, 0, 0};
        }
        reject(Error::Unsupported, "CIL operation outside scalar subset", ins.il_offset);
    }
}

struct BlockState {
    Index begin, end;
    Index target = absent;
    Index height = absent;
    Index output = absent;
    bool queued = false;
};

struct Handler {
    Index block;
    ValueType exception;
};

struct Switch {
    std::vector<Index> targets;
    std::optional<Index> selector;
};

struct Graph {
    std::vector<Rule> rules;
    std::vector<BlockState> blocks;
    std::vector<ir::ManagedBinding> bindings;
    std::vector<std::vector<Handler>> handlers;
    std::vector<Switch> switches;
    std::vector<bool> try_starts;
    std::vector<Index> region_entries;
};

bool terminal(Code code) {
    return code == Code::Br || code == Code::Leave || code == Code::Ret || code == Code::Jmp ||
           code == Code::Throw || code == Code::Rethrow || code == Code::Endfinally ||
           code == Code::Endfilter;
}

Graph build_graph(const std::vector<Decoded>& code, const VerifyInput& input) {
    // The decoder has already proved that targets are instruction starts.
    // A leader first marks a split, then holds its basic-block number.
    std::vector<Index> leaders(input.il.size, absent);
    leaders[0] = 0;
    Graph graph;
    if (input.managed) {
        const auto& regions = input.managed->regions;
        verify_regions(code, regions);
        for (const auto& region : regions) {
            leaders[region.try_offset] = 0;
            leaders[region.handler_offset] = 0;
            if (region.flags == 1) {
                leaders[region.type_or_filter] = 0;
            }
        }
    }
    graph.rules.reserve(code.size());
    Index transfer_offset = absent;
    bool borrows_frame = false;
    for (const auto& ins : code) {
        const Rule rule = classify(ins, input);
        if (ins.code == Code::Ldloca || ins.code == Code::Ldarga || ins.code == Code::Localloc) {
            borrows_frame = true;
        }
        if (transfer_offset == absent && (ins.code == Code::Jmp ||
            (!ins.prefixes.empty() && ins.prefixes[0].code == Code::Tail))) {
            transfer_offset = ins.il_offset;
        }
        if (!input.managed && needs_binding(rule.op) && input.bind == nullptr) {
            reject(Error::Unsupported, "Static binding not available", ins.il_offset);
        }
        graph.rules.push_back(rule);
        if (rule.branches) {
            leaders[ins.operand] = 0;
        }
        for (const auto target : ins.targets) {
            leaders[target] = 0;
        }
        if ((rule.branches || terminal(ins.code) || ins.code == Code::Switch) &&
            ins.next_offset < input.il.size) {
            leaders[ins.next_offset] = 0;
        }
    }
    // Do this once for the whole method. A borrow can outlive a basic block
    // even if the evaluation stack at the transfer carries only integers.
    if (transfer_offset != absent && input.managed) {
        const auto& signature = *input.managed;
        if (borrows_frame || !signature.regions.empty() ||
            std::any_of(signature.locals.begin(), signature.locals.end(), [](ValueType v) {
                return v.kind == Kind::ByRef || v.kind == Kind::Value;
            })) {
            reject(Error::Unsupported, "Frame transfer requires an unborrowed caller without EH",
                   transfer_offset);
        }
    }
    const auto count = static_cast<Index>(code.size());
    for (Index i = 0; i < count; ++i) {
        auto& block = leaders[code[i].il_offset];
        if (block != absent) {
            if (!graph.blocks.empty()) {
                graph.blocks.back().end = i;
            }
            block = static_cast<Index>(graph.blocks.size());
            graph.blocks.push_back({i, count});
        }
    }
    for (Index index = 0; index < graph.blocks.size(); ++index) {
        auto& block = graph.blocks[index];
        const Index last = block.end - 1;
        if (graph.rules[last].branches) {
            block.target = leaders[code[last].operand];
        } else if (code[last].code == Code::Switch) {
            if (graph.switches.empty()) {
                graph.switches.resize(graph.blocks.size());
            }
            for (const auto target : code[last].targets) {
                graph.switches[index].targets.push_back(leaders[target]);
            }
        }
    }
    if (input.managed) {
        graph.try_starts.resize(graph.blocks.size());
        if (!input.managed->regions.empty()) {
            graph.handlers.resize(graph.blocks.size());
        }
        for (const auto& region : input.managed->regions) {
            graph.try_starts[leaders[region.try_offset]] = true;
            graph.region_entries.push_back(leaders[region.try_offset]);
            auto& handlers = graph.handlers[leaders[region.try_offset]];
            ValueType exception{};
            if (region.flags == 0) {
                exception = {Kind::Ref, region.type_or_filter};
            } else if (region.flags == 1) {
                if (!input.managed->exception_type) {
                    reject(Error::Unsupported, "Missing filter object type", region.type_or_filter);
                }
                exception = {Kind::Ref, input.managed->exception_type};
                handlers.push_back({leaders[region.type_or_filter], exception});
            }
            handlers.push_back({leaders[region.handler_offset], exception});
        }
    }
    return graph;
}

// A missing predecessor and a reached state with no initialized locals are
// distinct. Once reached, facts can only shrink, including on loop backedges.
class Assignments {
public:
    Assignments(const VerifyInput& input, std::size_t blocks)
        : width_(input.init_locals ? 0 : (input.local_count + 63) / 64),
          locals_(input.local_count), blocks_(blocks) {
        if (width_ != 0 && blocks > max_assignment_words / width_) {
            throw Failure{Error::LimitExceeded, "Local assignment map limit exceeded"};
        }
        incoming_.resize(blocks * width_);
        current_.resize(width_);
        if (input.managed && !input.init_locals) {
            // Managed references start null even without InitLocals. This
            // does not initialize any other field of a composite local.
            for (Index i = 0; i < input.local_count; ++i) {
                if (input.managed->locals[i].kind == Kind::Ref) {
                    write(i);
                }
            }
        }
    }

    void enter(Index block) {
        for (Index i = 0; i < width_; ++i) {
            current_[i] = incoming_[block * width_ + i];
        }
        for (auto& fields : parts_) {
            fields.current = fields.incoming[block];
        }
    }

    void write(Index local) {
        if (width_ != 0) {
            current_[local / 64] |= Word{1} << (local % 64);
        }
        if (!index_.empty() && index_[local] != absent) {
            auto& fields = parts_[index_[local]];
            fields.current = fields.mask();
        }
    }

    bool readable(Index local) const {
        return width_ == 0 || (current_[local / 64] & (Word{1} << (local % 64))) != 0;
    }

    // All logical fields (including every GC and borrow slot) are written,
    // without granting whole-block raw-byte permission over padding bytes.
    bool fields_complete(Index local) const {
        return readable(local) ||
               (!index_.empty() && index_[local] != absent &&
                parts_[index_[local]].current == parts_[index_[local]].mask());
    }

    bool merge(Index block, bool first) {
        bool changed = first;
        for (Index i = 0; i < width_; ++i) {
            auto& word = incoming_[block * width_ + i];
            const Word next = first ? current_[i] : word & current_[i];
            changed = changed || word != next;
            word = next;
        }
        for (auto& fields : parts_) {
            auto& word = fields.incoming[block];
            const Word next = first ? fields.current : word & fields.current;
            changed = changed || word != next;
            word = next;
        }
        return changed;
    }

    Index width() const { return width_ + static_cast<Index>(parts_.size()); }

    bool partial(Index local) const {
        return !index_.empty() && index_[local] != absent && parts_[index_[local]].current;
    }

    bool covers(Index local, Index count, bool padded, Word required) const {
        if (readable(local)) {
            return true;
        }
        if (index_.empty() || index_[local] == absent) {
            return !required;
        }
        const auto& fields = parts_[index_[local]];
        return fields.count == count && fields.padded == padded &&
               (fields.current & required) == required;
    }

    // Allocate one entry word per block only for a local that actually has
    // a partial write. Earlier whole assignments already cover every leaf.
    void write_fields(Index local, Index count, bool padded, Word written,
                      Index offset, Index& remaining) {
        if (readable(local)) {
            return;
        }
        if (!written || !count || count > 64 || (written & ~(UINT64_MAX >> (64 - count)))) {
            reject(Error::Unsupported, "Invalid local field coverage", offset);
        }
        if (index_.empty() || index_[local] == absent) {
            // Charge seeding and merging this new column in the current block.
            const auto cost = blocks_ + 3 + (index_.empty() ? locals_ : 0);
            if (blocks_ > max_assignment_words / (width() + 1) || cost > remaining) {
                reject(Error::LimitExceeded, "Local field assignment map limit exceeded", offset);
            }
            remaining -= static_cast<Index>(cost);
            if (index_.empty()) {
                index_.resize(locals_, absent);
            }
            index_[local] = static_cast<Index>(parts_.size());
            parts_.push_back({count, padded, 0, std::vector<Word>(blocks_)});
            auto& fields = parts_.back();
            for (std::size_t i = 0; i < blocks_; ++i) {
                if (incoming_[i * width_ + local / 64] & (Word{1} << (local % 64))) {
                    fields.incoming[i] = fields.mask();
                }
            }
        }
        auto& fields = parts_[index_[local]];
        if (fields.count != count || fields.padded != padded) {
            reject(Error::Unsupported, "Inconsistent local field layout", offset);
        }
        fields.current |= written;
        if (!padded && fields.current == fields.mask()) {
            write(local);
        }
    }

    // Copy logical-only field completeness from a padded source local to dst
    // without granting physical whole-byte readability. Clears dst's whole
    // bit so an earlier write cannot upgrade copied unproven padding bytes.
    void write_logical(Index dst, Index src, Index offset, Index& remaining) {
        if (width_ == 0) {
            return;
        }
        if (index_.empty() || index_[src] == absent) {
            reject(Error::Unsupported, "Inconsistent local field layout", offset);
        }
        const auto count = parts_[index_[src]].count;
        const bool padded = parts_[index_[src]].padded;
        if (!padded || !count || count > 64) {
            reject(Error::Unsupported, "Invalid local field coverage", offset);
        }
        const auto mask = UINT64_MAX >> (64 - count);
        current_[dst / 64] &= ~(Word{1} << (dst % 64));
        if (index_[dst] == absent) {
            const auto cost = blocks_ + 3;
            if (blocks_ > max_assignment_words / (width() + 1) || cost > remaining) {
                reject(Error::LimitExceeded, "Local field assignment map limit exceeded", offset);
            }
            remaining -= static_cast<Index>(cost);
            index_[dst] = static_cast<Index>(parts_.size());
            parts_.push_back({count, true, 0, std::vector<Word>(blocks_)});
            auto& fields = parts_.back();
            for (std::size_t i = 0; i < blocks_; ++i) {
                if (incoming_[i * width_ + dst / 64] & (Word{1} << (dst % 64))) {
                    fields.incoming[i] = fields.mask();
                }
            }
        }
        auto& fields = parts_[index_[dst]];
        if (fields.count != count || !fields.padded) {
            reject(Error::Unsupported, "Inconsistent local field layout", offset);
        }
        fields.current = mask;
    }

private:
    struct Parts {
        Index count;
        bool padded;
        Word current;
        std::vector<Word> incoming;

        Word mask() const { return UINT64_MAX >> (64 - count); }
    };

    Index width_, locals_;
    std::size_t blocks_;
    std::vector<Word> incoming_;
    std::vector<Word> current_;
    std::vector<Index> index_;
    std::vector<Parts> parts_;
};

using Stack = std::vector<ValueType>;

bool float_slot(ValueType type) {
    return type.kind == Kind::F32 || type.kind == Kind::F64;
}

ValueType join(ValueType a, ValueType b, const VerifyInput& input, Index offset) {
    if (a == b) {
        return a;
    }
    if (a.kind != b.kind) {
        if (float_slot(a) && float_slot(b)) {
            // A phi with different physical encodings needs edge conversions.
            reject(Error::Unsupported, "Floating merge requires a common precision", offset);
        }
        if (input.managed && input.managed->checking_signatures &&
            ((a.kind == Kind::NativeInt && b.kind == Kind::ByRef) ||
             (a.kind == Kind::ByRef && b.kind == Kind::NativeInt))) {
            return {Kind::NativeInt, 0};
        }
        reject(Error::BadImage, "Incompatible evaluation stack kinds", offset);
    }
    if (a.kind == Kind::ByRef && a.type != 0 && a.type == b.type) {
        // A consumer must be legal on every incoming path. A new controlled
        // predecessor re-queues an earlier, writable entry for verification.
        return {Kind::ByRef, a.type, a.readonly_byref || b.readonly_byref};
    }
    if (float_slot(a)) {
        // Anonymous intermediates have the same primitive identity as their
        // declared counterpart. Retain that identity for later predecessors.
        if (a.type && b.type) {
            reject(Error::BadImage, "Inconsistent floating primitive identity", offset);
        }
        return a.type ? a : b;
    }
    if (a.kind == Kind::I32 || a.kind == Kind::NativeInt || a.kind == Kind::I64) {
        return {a.kind, 0};
    }
    if (a.kind == Kind::Ref) {
        const auto compatible = input.managed->compatible;
        if (a.type == 0) {
            return b;
        }
        if (b.type == 0 || (compatible && compatible(input.context, b, a))) {
            return a;
        }
        if (compatible && compatible(input.context, a, b)) {
            return b;
        }
        if (compatible && input.managed->common_reference) {
            const auto type = input.managed->common_reference(input.context, a.type, b.type);
            const ValueType shared{Kind::Ref, type};
            if (type && compatible(input.context, a, shared) && compatible(input.context, b, shared)) {
                return shared;
            }
        }
    }
    reject(Error::Unsupported, "No proven common stack type", offset);
}

bool is_byref_like_box(const VerifyInput& input, const Decoded& ins, const Rule& rule,
                       const Graph& graph) {
    return input.managed && input.managed->is_byref_like && ins.code == Code::Box && rule.bound &&
           graph.bindings[rule.symbol].value.type != 0 &&
           input.managed->is_byref_like(input.context, graph.bindings[rule.symbol].value.type);
}

void step_managed(Graph& graph, Rule& rule, const Decoded& ins, Stack& stack,
                  const VerifyInput& input, const Decoded* next) {
    const auto& managed = *input.managed;
    if (!rule.bound) {
        if (const auto operation = binding_for(ins)) {
            const bool constrained = ins.prefixes.size() == 1 &&
                                     ins.prefixes[0].code == Code::Constrained;
            const bool static_virtual = constrained && *operation == ManagedOp::Call;
            if (static_virtual ? !managed.bind_static_virtual : !managed.bind) {
                reject(Error::Unsupported, "Missing managed binder", ins.il_offset);
            }
            try {
                rule.symbol = static_cast<Index>(graph.bindings.size());
                graph.bindings.push_back(static_virtual
                    ? managed.bind_static_virtual(input.context, ins.operand, ins.prefixes[0].operand,
                                                  ins.il_offset, managed.checking_signatures)
                    : managed.bind(input.context, *operation, ins.operand, ins.il_offset));
                const bool tail = ins.prefixes.size() == 1 && ins.prefixes[0].code == Code::Tail;
                if (ins.code == Code::Jmp || tail) {
                    auto& target = graph.bindings.back();
                    if (!target.symbol || target.service || target.owner.kind != Kind::Void ||
                        target.constructor || !managed.can_transfer ||
                        !managed.can_transfer(input.context, target.symbol)) {
                        reject(Error::Unsupported, "Frame transfer needs an ordinary static IL target",
                               ins.il_offset);
                    }
                    target.transfer = tail ? ir::CallTransfer::Tail : ir::CallTransfer::Jump;
                }
                if (constrained && *operation == ManagedOp::CallVirt) {
                    if (!managed.constrained) {
                        reject(Error::Unsupported, "Missing constraint resolver", ins.il_offset);
                    }
                    graph.bindings.back().constrained_type =
                        managed.constrained(input.context, ins.prefixes[0].operand, ins.il_offset);
                }
            } catch (Failure& failure) {
                if (failure.il_offset == unknown_offset) {
                    failure.il_offset = ins.il_offset;
                }
                throw;
            }
            rule.bound = true;
        }
    }
    if (ins.code == Code::Call && rule.bound && managed.write_summary) {
        auto& target = graph.bindings[rule.symbol];
        const auto owner_kind = target.owner.kind;
        const bool value_owner = owner_kind == Kind::Value || owner_kind == Kind::I32 ||
                                 owner_kind == Kind::I64 || owner_kind == Kind::NativeInt ||
                                 owner_kind == Kind::F32 || owner_kind == Kind::F64;
        const auto count = target.parameters.size();
        if (!target.readonly_receiver && target.symbol && value_owner &&
            !target.constructor && !target.service && !target.constrained_type &&
            !target.delegate && !target.host_callback && !target.argument_frame &&
            !target.returns_typed_reference && !target.writes_last_argument &&
            !target.writes_receiver && target.transfer == ir::CallTransfer::Normal &&
            target.vararg_start == UINT32_MAX && stack.size() > count) {
            const auto receiver = stack[stack.size() - 1 - count];
            if (receiver.kind == Kind::ByRef && receiver.readonly_byref) {
                const auto* summary = managed.write_summary(input.context, target, ins.il_offset);
                if (summary && summary->is_readonly(0)) {
                    target.readonly_receiver = true;
                }
            }
        }
    }
    if (ins.code == Code::Callvirt && rule.bound && managed.readonly_constrained) {
        auto& target = graph.bindings[rule.symbol];
        const auto count = target.parameters.size();
        if (!target.readonly_receiver && target.symbol && target.constrained_type &&
            target.owner.kind != Kind::Void && !target.constructor && !target.service &&
            !target.delegate && !target.function && !target.host_callback &&
            !target.argument_frame && !target.returns_typed_reference &&
            !target.writes_last_argument && !target.writes_receiver &&
            target.transfer == ir::CallTransfer::Normal &&
            target.vararg_start == UINT32_MAX && stack.size() > count) {
            const auto receiver = stack[stack.size() - 1 - count];
            if (receiver.kind == Kind::ByRef && receiver.readonly_byref &&
                receiver.type == target.constrained_type &&
                managed.readonly_constrained(input.context, target, ins.il_offset,
                                             managed.checking_signatures)) {
                target.readonly_receiver = true;
            }
        }
    }
    const auto result = transfer(managed, ins, stack,
                                 rule.bound ? &graph.bindings[rule.symbol] : nullptr, input.context, next);
    if (result.op != Op::Nop) {
        rule.op = result.op;
    } else if (is_byref_like_box(input, ins, rule, graph)) {
        rule.op = Op::Nop;
    } else if (!managed.checking_signatures && (rule.op == Op::Managed || needs_binding(rule.op))) {
        reject(Error::Unsupported, "Missing typed lowering", ins.il_offset);
    }
    rule.managed = result.managed;
    rule.result = result.output;
    rule.clear_stack = result.clear_stack;
    rule.pop = result.pop;
    rule.push = result.output.kind == Kind::Void ? 0 : 1;
    if (rule.pop > stack.size()) {
        reject(Error::BadImage, "Typed evaluation stack underflow", ins.il_offset);
    }
    if (rule.managed == ManagedOp::NewDelegate) {
        auto& binding = graph.bindings[rule.symbol];
        binding.receiver_type = stack[stack.size() - rule.pop].type;
    }
    if ((ins.code == Code::Callvirt || ins.code == Code::Ldvirtftn) && rule.pop && rule.bound) {
        graph.bindings[rule.symbol].receiver_type = stack[stack.size() - rule.pop].type;
    }
    if (result.storage.kind != Kind::Void || result.numeric != ir::Numeric::None) {
        if (!rule.bound) {
            rule.symbol = static_cast<Index>(graph.bindings.size());
            graph.bindings.emplace_back();
            rule.bound = true;
        }
        auto& binding = graph.bindings[rule.symbol];
        const auto first = stack[stack.size() - rule.pop];
        if (result.numeric != ir::Numeric::None) {
            binding.numeric = result.numeric;
            binding.value = first;
        } else {
            binding.owner = first;
            binding.value = result.storage;
        }
    }
    stack.resize(rule.clear_stack ? 0 : stack.size() - rule.pop);
    if (rule.push) {
        stack.push_back(rule.result);
    }
}

// Conditional reachability uses the same work queue as stack and assignment
// checking. A newly reached predecessor can erase knowledge and re-open an
// edge. Nothing is emitted until that process has converged.
class ValueFlow {
public:
    ValueFlow(const VerifyInput& input, const std::vector<Decoded>& code, std::size_t blocks)
        : frame_(input.argument_count + input.local_count) {
        if (!input.managed) {
            return;
        }
        const auto& arguments = input.managed->argument_facts;
        if (!arguments.empty() && arguments.size() != input.argument_count) {
            throw Failure{Error::InternalError, "Argument evidence count mismatch"};
        }
        exposed_.resize(frame_);
        // Only a direct, single-entry address handoff can carry an initial
        // byte. Never put this fact on a local, stack slot or byref alias.
        std::vector<bool> targets(input.il.size);
        Index reentry = absent;
        for (const auto& ins : code) {
            const auto mark = [&](Index offset) {
                targets[offset] = true;
                if (offset <= ins.il_offset) {
                    reentry = (std::min)(reentry, offset);
                }
            };
            if (ins.code == Code::Leave || (ins.code >= Code::Br && ins.code <= Code::BltUn)) {
                mark(ins.operand);
            }
            for (const auto target : ins.targets) {
                mark(target);
            }
        }
        for (const auto& region : input.managed->regions) {
            reentry = (std::min)(reentry, region.handler_offset);
            if (region.flags == 1) {
                reentry = (std::min)(reentry, region.type_or_filter);
            }
        }
        if (!arguments.empty() && code.size() >= 2 && code[0].code == Code::Ldarg &&
            code[1].code == Code::LdindU1 && code[1].il_offset < reentry) {
            const auto initial = arguments[code[0].operand];
            if (initial.kind == FactKind::InitialByte && initial.bits <= 1) {
                entry_load_ = {FactKind::I32, initial.bits};
            }
        }
        // An address can be copied and later passed to arbitrary callees.
        // Never retain a fact about a variable whose address can be observed.
        for (Index i = 0; i < code.size(); ++i) {
            const auto& ins = code[i];
            if (ins.code == Code::Ldarga) {
                exposed_[ins.operand] = true;
            } else if (ins.code == Code::Ldloca) {
                const auto slot = input.argument_count + ins.operand;
                // Before its first address is formed the local cannot have
                // aliases. Allow a single non-address load of the preceding
                // argument, with no edge bypassing the constant or its store.
                if (!exposed_[slot] && input.managed->locals[ins.operand].kind == Kind::I32 &&
                    i >= 2 && i + 1 < code.size() && code[i + 1].code == Code::Call &&
                    code[i + 1].il_offset < reentry && !targets[code[i + 1].il_offset] &&
                    !targets[ins.il_offset] && !targets[code[i - 1].il_offset]) {
                    Index store = i - 1;
                    const auto op = code[store].code;
                    if (op == Code::Ldloc || op == Code::Ldarg || op == Code::Ldsfld ||
                        op == Code::Ldnull) {
                        --store;
                    }
                    if (store && code[store].code == Code::Stloc &&
                        code[store].operand == ins.operand && !targets[code[store].il_offset] &&
                        code[store - 1].code == Code::LdcI4 && code[store - 1].operand <= 1) {
                        if (hand_off_.empty()) {
                            hand_off_.resize(code.size());
                        }
                        hand_off_[i + 1] = {FactKind::InitialByte, code[store - 1].operand};
                    }
                }
                exposed_[slot] = true;
            }
        }
        if (!input.managed->regions.empty()) {
            Index first_region = absent;
            for (const auto& r : input.managed->regions) {
                first_region = (std::min)(first_region, (std::min)(r.try_offset, r.handler_offset));
                if (r.flags == 1) {
                    first_region = (std::min)(first_region, r.type_or_filter);
                }
            }
            stable_.resize(frame_);
            std::vector<bool> stored(input.local_count);
            for (Index i = 0; i < input.argument_count; ++i) {
                stable_[i] = !exposed_[i] && input.managed->arguments[i].kind == Kind::Ref;
            }
            for (const auto& ins : code) {
                if (ins.code == Code::Starg) {
                    stable_[ins.operand] = false;
                } else if (ins.code == Code::Stloc) {
                    const Index slot = input.argument_count + ins.operand;
                    stable_[slot] = !stored[ins.operand] && !exposed_[slot] &&
                                    ins.il_offset < first_region &&
                                    input.managed->locals[ins.operand].kind == Kind::Ref;
                    stored[ins.operand] = true;
                }
            }
        }
        entries_.resize(blocks);
        visits_.resize(blocks);
        proofs_.resize(code.size());
        calls_.resize(code.size());
        current_.resize(frame_);
        bool exposed_object = false;
        for (Index i = 0; i < arguments.size(); ++i) {
            const auto slot = input.managed->arguments[i];
            const bool float_arg = float_slot(slot);
            const bool float_fact = arguments[i].kind == FactKind::F32 ||
                                    arguments[i].kind == FactKind::F64;
            if (!exposed_[i] && arguments[i].kind != FactKind::InitialByte &&
                (float_arg ? float_fact_matches(slot, arguments[i]) : !float_fact)) {
                current_[i] = arguments[i];
            } else if (arguments[i].kind == FactKind::Fresh) {
                exposed_object = true;
            }
        }
        if (exposed_object) {
            for (auto& fact : current_) {
                if (fact.kind == FactKind::Fresh) {
                    fact = {};
                }
            }
        }
    }

    void handler(Index index, std::size_t height) {
        current_.assign(frame_ + height, {});
        if (!entries_[index].empty()) {
            for (Index i = 0; i < frame_; ++i) {
                current_[i] = stable_reference(i, entries_[index][i]);
            }
        }
    }

    void enter(Index index) {
        if (visits_[index] < UINT32_MAX) {
            ++visits_[index];
        }
        current_ = entries_[index];
    }

    std::optional<Index> selector() const {
        const auto value = current_.back();
        return value.kind == FactKind::I32 ? std::optional<Index>{value.bits} : std::nullopt;
    }

    bool merge(Index index, bool first, bool back_edge, Index offset, Index& remaining) {
        if (current_.size() > remaining) {
            reject(Error::LimitExceeded, "Value proof map limit exceeded", offset);
        }
        remaining -= static_cast<Index>(current_.size());
        auto& old = entries_[index];
        if (first) {
            old = current_;
            return true;
        }
        if (back_edge && visits_[index] >= 4u) {
            const auto before = old;
            if (!ir::meet_facts(old, current_)) {
                return false;
            }
            for (std::size_t i = 0; i < old.size(); ++i) {
                old[i] = ir::widen_fact(before[i], old[i]);
            }
            return true;
        }
        return ir::meet_facts(old, current_);
    }

    void step(Index index, const Graph& graph, const Decoded& ins, const VerifyInput& input,
              Index& remaining) {
        const auto& rule = graph.rules[index];
        const auto first = current_.size() - rule.pop;
        const Fact left = rule.pop ? current_[first] : Fact{};
        const Fact right = rule.pop > 1 ? current_[first + 1] : Fact{};
        if (rule.branches && rule.pop) {
            const auto taken = branch_taken(rule.op, left, right);
            if (taken.has_value()) {
                proofs_[index] = ir::BranchProof{ins.il_offset, rule.op, left, right,
                                                *taken, ins.operand, ins.next_offset};
            } else {
                proofs_[index].reset();
            }
        }

        Fact output{};
        switch (ins.code) {
        case Code::Ldarg:
        case Code::Ldloc:
        case Code::Starg:
        case Code::Stloc: {
            const bool local = ins.code == Code::Ldloc || ins.code == Code::Stloc;
            const auto slot = (local ? input.argument_count : 0) + ins.operand;
            if (rule.push) {
                output = current_[slot];
                if (rule.op == Op::ConvI1 || rule.op == Op::ConvU1 ||
                    rule.op == Op::ConvI2 || rule.op == Op::ConvU2) {
                    output = fold(rule.op, output, {});
                }
            } else if (!exposed_[slot]) {
                current_[slot] = left;
            } else if (left.kind == FactKind::Fresh) {
                for (auto& fact : current_) {
                    if (fact.kind == FactKind::Fresh) {
                        fact = {};
                    }
                }
            }
            break;
        }
        case Code::Dup: output = current_.back(); break;
        case Code::Ldflda:
            if (graph.bindings[rule.symbol].service ||
                (graph.bindings[rule.symbol].owner.kind != Kind::Value &&
                 graph.bindings[rule.symbol].owner.kind != Kind::Ref)) break;
            [[fallthrough]];
        case Code::Ldloca: case Code::Ldarga: case Code::Ldsflda: case Code::Ldelema:
            // A successful address operation identifies actual storage. This
            // says nothing about its contents or a byref loaded from a field.
            if (rule.result.kind == Kind::ByRef) output = {FactKind::NonNull};
            break;
        case Code::LdcI4: output = {FactKind::I32, ins.operand}; break;
        case Code::LdcR4: output = {FactKind::F32, ins.operand}; break;
        case Code::LdcR8:
            output = {FactKind::F64, ins.operand};
            output.high_bits = ins.high;
            break;
        case Code::Ldnull: output = {FactKind::Null}; break;
        case Code::Box: {
            const auto& type = graph.bindings[rule.symbol];
            // Only a non-nullable value allocates a fresh box of this
            // exact type. Reference box preserves null and Nullable<T>
            // carries its underlying type in owner and can also yield null.
            // A closed scalar value (including an enum, float or native int)
            // travels as its stack kind. The box uses the operand's nominal
            // identity, never the evaluation stack's reduced integer type.
            const auto scalar_value = type.value.kind == Kind::I32 || type.value.kind == Kind::I64 ||
                                      type.value.kind == Kind::F32 || type.value.kind == Kind::F64 ||
                                      type.value.kind == Kind::NativeInt;
            if (type.owner.kind == Kind::Void && (type.value.kind == Kind::Value ||
                (scalar_value && type.symbol && type.symbol == type.value.type))) {
                const bool byref_like = input.managed->is_byref_like && type.value.type != 0 &&
                                        input.managed->is_byref_like(input.context, type.value.type);
                output = {FactKind::NonNull, 0, 0, byref_like ? 0u : type.value.type};
            }
            break;
        }
        case Code::Isinst: case Code::Castclass:
            // Both operations preserve null on normal completion. Keep the
            // original site so resolution and execution are still required.
            if (left.kind == FactKind::Null ||
                (left.kind == FactKind::NonNull && left.object_type &&
                 input.managed->compatible && input.managed->compatible(
                     input.context, {Kind::Ref, left.object_type}, rule.result))) {
                output = left;
            }
            break;
        case Code::LdindU1:
            if (index == 1) {
                output = entry_load_;
            }
            break;
        case Code::Ldstr: {
            const auto length = graph.bindings[rule.symbol].string_length;
            output = length == unknown_offset ? Fact{FactKind::NonNull}
                                              : Fact{FactKind::StringLiteral, length};
            break;
        }
        case Code::Ldfld: case Code::Ldsfld:
            if (ins.code == Code::Ldfld && input.managed->fold_call && graph.bindings[rule.symbol].service) {
                auto argument = left;
                drop_relation(argument);
                output = input.managed->fold_call(input.context, graph.bindings[rule.symbol], &argument, 1);
            }
            if (rule.result.kind == Kind::Ref && output.kind == FactKind::Unknown &&
                input.managed->maybe_array) {
                const auto hint = input.managed->maybe_array(input.context, rule.result);
                if (hint.kind == FactKind::MaybeArray && hint.element_type) {
                    output = {FactKind::MaybeArray, 0, hint.element_type};
                } else if (hint.kind == FactKind::MaybeReducedArray && hint.bits) {
                    output = {FactKind::MaybeReducedArray, hint.bits};
                }
            }
            break;
        case Code::Newarr:
            output = left.kind == FactKind::I32 || left.kind == FactKind::NativeUInt32
                ? Fact{FactKind::Array, left.bits, graph.bindings[rule.symbol].value.type}
                : Fact{FactKind::NonNull, 0, graph.bindings[rule.symbol].value.type};
            break;
        case Code::Ldlen:
            output = fold_length(left);
            break;
        case Code::Sizeof:
            if (input.managed->storage_size) {
                output = {FactKind::I32, input.managed->storage_size(input.context,
                    graph.bindings[rule.symbol].symbol)};
            }
            break;
        case Code::Ldtoken: output = {FactKind::TypeToken, graph.bindings[rule.symbol].symbol}; break;
        case Code::Ldvirtftn:
            calls_[index] = {current_.back()};
            break;
        case Code::Jmp:
            // Forward argument slots as they stand here, including starg.
            // No evaluation values or uninitialized locals are transferred.
            if (input.argument_count > remaining) {
                reject(Error::LimitExceeded, "Jump proof work exceeded", ins.il_offset);
            }
            remaining -= input.argument_count;
            calls_[index].assign(current_.begin(), current_.begin() + input.argument_count);
            break;
        case Code::Mkrefany:
            output = {FactKind::TypedReferent, graph.bindings[rule.symbol].symbol};
            break;
        case Code::Refanytype:
            if (left.kind == FactKind::TypedReferent && left.bits) {
                output = {FactKind::TypeToken, left.bits};
            }
            break;
        case Code::Newobj: case Code::Call: case Code::Callvirt: {
            if (rule.pop > remaining) {
                reject(Error::LimitExceeded, "Call proof work exceeded", ins.il_offset);
            }
            remaining -= rule.pop;
            auto& args = calls_[index];
            args.assign(current_.end() - rule.pop, current_.end());
            if (!args.empty() && !hand_off_.empty() && hand_off_[index].kind == FactKind::InitialByte) {
                args.back() = hand_off_[index];
            }
            if (ins.code == Code::Newobj) {
                if (rule.result.kind == Kind::Ref) {
                    output = {FactKind::NonNull};
                }
            } else if (rule.push && input.managed->fold_call) {
                for (auto& argument : args) {
                    drop_relation(argument);
                }
                output = input.managed->fold_call(input.context, graph.bindings[rule.symbol],
                                                  args.data(), rule.pop);
            }
            break;
        }
        case Code::Leave:
            // A finally on this edge can update arbitrary frame locals.
            if (frame_ > remaining) {
                reject(Error::LimitExceeded, "Leave proof work exceeded", ins.il_offset);
            }
            remaining -= frame_;
            for (Index i = 0; i < frame_; ++i) {
                current_[i] = stable_reference(i, current_[i]);
            }
            break;
        default:
            if (rule.push && rule.op != Op::Managed) {
                output = rule.op == Op::Nop ? left : fold(rule.op, left, right);
            }
        }
        if (rule.op == Op::Managed && input.managed->field_step) {
            if (current_.size() > remaining) {
                reject(Error::LimitExceeded, "Field proof work exceeded", ins.il_offset);
            }
            const auto count = static_cast<Index>(current_.size());
            remaining -= count;
            const ir::ManagedBinding empty{};
            const auto& binding = rule.bound ? graph.bindings[rule.symbol] : empty;
            const auto extra = input.managed->field_step(input.managed->field_context, rule.managed,
                                                         binding, current_.data(), count, rule.pop);
            if (extra.kind != FactKind::Unknown) {
                output = extra;
            }
        }
        if (ins.code == Code::Newobj && rule.result.kind == Kind::Ref) {
            output.object_type = rule.result.type;
        }
        if (rule.bound && graph.bindings[rule.symbol].nonzero_result) {
            output = {FactKind::NonzeroWord};
        }
        current_.resize(rule.clear_stack ? frame_ : first);
        if (rule.push) {
            // Keep IEEE-754 constant facts strictly partitioned from integer
            // and reference domains so float bits never satisfy integer tests.
            if (float_slot(rule.result)) {
                current_.push_back(float_fact_matches(rule.result, output) ? output : Fact{});
            } else if (output.kind == FactKind::F32 || output.kind == FactKind::F64) {
                current_.push_back({});
            } else {
                current_.push_back(output);
            }
        }
    }

    const ir::BranchProof* proof(Index i) const {
        return proofs_.empty() || !proofs_[i] ? nullptr : &*proofs_[i];
    }

    std::vector<Fact> take_arguments(Index i) {
        for (auto& fact : calls_[i]) {
            drop_relation(fact);
        }
        return std::move(calls_[i]);
    }

private:
    static bool float_fact_matches(ValueType slot, const Fact& fact) noexcept {
        return (slot.kind == Kind::F32 && fact.kind == FactKind::F32 && fact.high_bits == 0) ||
               (slot.kind == Kind::F64 && fact.kind == FactKind::F64);
    }

    // Method-local identities are not meaningful in a different frame.
    static void drop_relation(Fact& fact) {
        if (fact.kind == FactKind::NativeLength) {
            fact = {};
        } else {
            fact.length_key = 0;
            fact.order_key = 0;
        }
    }

    Fact stable_reference(Index slot, Fact value) const {
        if (stable_.empty() || !stable_[slot]) {
            return {};
        }
        // The reference cannot change, but field contents might have.
        return value.kind == FactKind::Fresh ? Fact{FactKind::NonNull, 0, 0, value.object_type} : value;
    }

    Index frame_;
    std::vector<bool> exposed_;
    std::vector<bool> stable_;
    std::vector<Fact> hand_off_;
    Fact entry_load_;
    std::vector<Fact> current_;
    std::vector<std::vector<Fact>> entries_;
    std::vector<Index> visits_;
    std::vector<std::vector<Fact>> calls_;
    std::vector<std::optional<ir::BranchProof>> proofs_;
};

// Keep direct, whole-local addresses until the consuming instruction.
// This distinguishes an initialized ref argument from a fresh output.
struct LocalAddress {
    Index depth, local, offset;
    bool needs_write;
    WriteField path{};
    bool logical_only = false; // All logical fields written, padding bytes excluded.
    bool by_value = false;     // Loaded struct value carrying unproven padding bytes.
};

// Track only those evaluation stacks carrying an unassigned local. No
// byref identity is inferred at a join: every origin must agree, including
// earlier initialized ref arguments. Exceptional entries have no such stack.
class AddressEntries {
public:
    explicit AddressEntries(std::size_t count) : blocks_(count) {}

    void merge(Index destination, bool first, const std::vector<LocalAddress>& current,
               Index offset, Index& remaining) {
        if (entries_.empty() && current.empty()) return;
        if (entries_.empty()) {
            charge(blocks_, offset, remaining);
            entries_.resize(blocks_);
        }
        auto& saved = entries_[destination];
        charge(current.size(), offset, remaining);
        if (first) {
            saved = current;
            return;
        }
        if (saved.size() != current.size() ||
            !std::equal(saved.begin(), saved.end(), current.begin(),
                        [](const LocalAddress& a, const LocalAddress& b) {
                            return a.depth == b.depth && a.local == b.local && a.offset == b.offset &&
                                   a.needs_write == b.needs_write && a.logical_only == b.logical_only &&
                                   a.by_value == b.by_value;
                        })) {
            reject(Error::Unsupported, "Inconsistent pending local addresses", offset);
        }
    }

    void enter(Index block, std::vector<LocalAddress>& stack, Index offset, Index& remaining) const {
        if (entries_.empty()) return;
        charge(entries_[block].size(), offset, remaining);
        stack = entries_[block];
    }

private:
    static void charge(std::size_t count, Index offset, Index& remaining) {
        if (count > remaining) {
            reject(Error::LimitExceeded, "Pending local address work exceeded", offset);
        }
        remaining -= static_cast<Index>(count);
    }

    std::size_t blocks_;
    std::vector<std::vector<LocalAddress>> entries_;
};

// A projection stays tied to one uninitialized root. It may be narrowed
// through an inline field, never passed to a whole-local writer.
void transfer_field(LocalAddress source, std::vector<LocalAddress>& addresses, std::size_t begin,
                    Assignments& facts, const Decoded& ins, const Rule& rule,
                    const Graph& graph, const VerifyInput& input, Index& remaining) {
    const auto& managed = *input.managed;
    const auto& binding = graph.bindings[rule.symbol];
    const auto& parent = source.path;
    const auto owner = parent.count ? parent.value : managed.locals[source.local].type;
    if (!managed.project_local_field || !binding.symbol || binding.service ||
        managed.locals[source.local].kind != Kind::Value || binding.owner.kind != Kind::Value ||
        binding.owner.type != owner || binding.value.kind == Kind::ByRef) {
        reject(Error::Unsupported, "Unverified local field projection", ins.il_offset);
    }
    auto path = managed.project_local_field(input.context, binding.symbol, owner);
    if (!path.mask() || !path.value || path.value != binding.value.type) {
        reject(Error::Unsupported, "No local field coverage", ins.il_offset);
    }
    const bool field_padded = path.padded;
    if (parent.count) {
        if ((path.padded && !parent.padded) || path.count != parent.span) {
            reject(Error::Unsupported, "Inconsistent nested field layout", ins.il_offset);
        }
        path.ordinal += parent.ordinal;
        path.count = parent.count;
        path.padded = parent.padded;
    }
    const auto bits = path.mask();
    addresses.resize(begin);
    if (ins.code == Code::Stfld) {
        facts.write_fields(source.local, path.count, path.padded, bits, ins.il_offset, remaining);
    } else if (ins.code == Code::Ldflda) {
        if (binding.value.kind != Kind::Value) {
            reject(Error::Unsupported, "Unverified local field address", ins.il_offset);
        }
        if (!source.needs_write && source.logical_only) {
            if (!field_padded) return;
            source.path = path;
            addresses.push_back(source);
            return;
        }
        source.path = path;
        addresses.push_back(source);
    } else if (!facts.covers(source.local, path.count, path.padded, bits)) {
        reject(Error::Unsupported, "Unproven local field initialization", ins.il_offset);
    }
}

// Repeated local numbers denote exactly the same storage. Every fresh
// occurrence must independently pass the read, write and escape checks.
bool apply_output_summary(const std::vector<LocalAddress>& addresses, std::size_t begin,
                          Assignments& facts, const ir::ManagedBinding& call,
                          const VerifyInput& input, Index base, Index count,
                          Index offset, Index& remaining) {
    if (!input.managed || !input.managed->write_summary || !call.symbol || call.service ||
        call.host_callback || call.delegate || call.constrained_type ||
        call.function || call.argument_frame || call.returns_typed_reference ||
        call.transfer != ir::CallTransfer::Normal || call.vararg_start != UINT32_MAX) {
        return false;
    }
    const auto owner_kind = call.owner.kind;
    const bool value_owner = owner_kind == Kind::Value || owner_kind == Kind::I32 ||
                             owner_kind == Kind::I64 || owner_kind == Kind::NativeInt ||
                             owner_kind == Kind::F32 || owner_kind == Kind::F64;
    if (call.constructor) {
        if (owner_kind != Kind::Value || !call.owner.type || call.owner.readonly_byref ||
            call.readonly_receiver || call.value.kind != Kind::Void ||
            !input.managed->fixed_value_constructor ||
            !input.managed->fixed_value_constructor(input.context, call)) {
            return false;
        }
    } else if (owner_kind != Kind::Void && owner_kind != Kind::Ref) {
        if (!value_owner || !call.owner.type || call.owner.readonly_byref) {
            return false;
        }
    }
    const Index receiver = owner_kind == Kind::Void ? 0u : 1u;
    if (count != call.parameters.size() + receiver) {
        return false;
    }
    // Charge each substitution, even on a cached lookup.
    const auto work = 1 + 3 * count;
    if (work > remaining) {
        reject(Error::LimitExceeded, "Output substitution work exceeded", offset);
    }
    remaining -= work;
    const auto summary = input.managed->write_summary(input.context, call, offset);
    if (!summary || !summary->complete || !summary->reach_normal ||
        summary->arguments.size() != count ||
        summary->returns_value != (call.value.kind != Kind::Void)) {
        return false;
    }
    auto next = begin;
    for (Index i = (call.constructor || value_owner) ? 0u : receiver; i < count; ++i) {
        const auto formal = i < receiver
            ? ValueType{Kind::ByRef, call.owner.type,
                        call.owner.readonly_byref || call.readonly_receiver}
            : call.parameters[i - receiver];
        if (formal.kind != Kind::ByRef) {
            continue;
        }
        const auto& effect = summary->arguments[i];
        if (effect.referent != formal.type || !effect.consistent()) {
            return false;
        }
        if (next == addresses.size() || addresses[next].depth != base + i) {
            continue;
        }
        const auto& actual = addresses[next++];
        const auto& local = input.managed->locals[actual.local];
        if (actual.path.count || actual.by_value || formal.type != local.type ||
            effect.may_escape ||
            (actual.needs_write && formal.readonly_byref) ||
            (actual.logical_only && !input.managed->forbid_raw_bytes)) {
            return false;
        }
        if (actual.needs_write && !summary->permits(i)) {
            const auto& fields = effect.fields;
            if (!input.managed->project_local_field || local.kind != Kind::Value ||
                !fields.guaranteed || !fields.count ||
                !facts.covers(actual.local, fields.count, fields.padded, fields.required)) {
                return false;
            }
        }
    }
    if (next == begin || next != addresses.size()) {
        return false;
    }
    // Handlers use the protected-region entry. Only the normal successor
    // receives these assignments. Setting the same bit twice is harmless.
    for (auto i = begin; i < next; ++i) {
        const auto& actual = addresses[i];
        if (!actual.needs_write) {
            if (actual.logical_only && !input.managed->checking_signatures) {
                input.managed->forbid_raw_bytes(input.context,
                                                input.managed->locals[actual.local].type, offset);
            }
            continue;
        }
        const auto& effect = summary->arguments[actual.depth - base];
        if (effect.must_write_normal) {
            facts.write(actual.local);
        } else {
            const auto& fields = effect.fields;
            facts.write_fields(actual.local, fields.count, fields.padded, fields.guaranteed,
                               offset, remaining);
        }
    }
    return true;
}

// Virtual dispatch is closed only after all methods have been visited.
// A request here is a plan-local condition, never a cached implementation
// summary. The adapter must discharge it for every actual receiver.
bool require_virtual_writes(const std::vector<LocalAddress>& addresses, std::size_t begin,
                              Assignments& facts, const ir::ManagedBinding& call,
                              const VerifyInput& input, Index base, Index count,
                              Index offset, Index& remaining) {
    if (!input.managed || !input.managed->require_virtual_writes ||
        !call.symbol || call.owner.kind != Kind::Ref || !call.owner.type ||
        call.parameters.size() + 1 != count || call.constructor || call.service ||
        call.host_callback || call.delegate || call.function || call.constrained_type ||
        call.argument_frame || call.returns_typed_reference ||
        call.transfer != ir::CallTransfer::Normal || call.vararg_start != UINT32_MAX) {
        return false;
    }
    const auto work = 1 + 2 * count;
    if (work > remaining) {
        reject(Error::LimitExceeded, "Virtual output work exceeded", offset);
    }
    remaining -= work;
    auto next = begin;
    for (Index i = 1; i < count; ++i) {
        const auto& formal = call.parameters[i - 1];
        if (formal.kind != Kind::ByRef) continue;
        if (!formal.type || formal.readonly_byref || next == addresses.size()) return false;
        const auto& actual = addresses[next++];
        if (actual.depth != base + i || actual.path.count || actual.by_value ||
            input.managed->locals[actual.local].type != formal.type) {
            return false;
        }
    }
    if (next == begin || next != addresses.size() ||
        !input.managed->require_virtual_writes(input.context, call, offset,
                                                  input.managed->checking_signatures)) {
        return false;
    }
    // All mutable address positions, including repeated aliases, must
    // independently prove a whole write. Handlers retain their entry facts.
    for (auto i = begin; i < next; ++i) facts.write(addresses[i].local);
    return true;
}

void update_assignment(std::vector<LocalAddress>& addresses, Assignments& facts,
                       const Decoded& ins, const Rule& rule, const Graph& graph,
                       Index height, const VerifyInput& input, Index& remaining, bool next_is_field) {
    const bool signatures = input.managed && input.managed->checking_signatures;
    if (ins.code == Code::Ldloc && !facts.fields_complete(ins.operand)) {
        // A partially assigned value copy is only a carrier to the next
        // ldfld in this block. No other use or branch may observe it.
        if (!next_is_field || !input.managed || !input.managed->project_local_field ||
            input.managed->locals[ins.operand].kind != Kind::Value || !facts.partial(ins.operand)) {
            reject(Error::Unsupported, "Unproven local initialization", ins.il_offset);
        }
        addresses.push_back({height, ins.operand, ins.il_offset, true});
        return;
    }
    if (ins.code == Code::Ldloc && !facts.readable(ins.operand)) {
        if (!input.managed || !input.managed->forbid_raw_bytes ||
            input.managed->locals[ins.operand].kind != Kind::Value) {
            reject(Error::Unsupported, "Unproven local initialization", ins.il_offset);
        }
        addresses.push_back({height, ins.operand, ins.il_offset, false, {}, true, true});
        return;
    }
    if (ins.code == Code::Dup && !addresses.empty() && addresses.back().depth + 1 == height) {
        if (addresses.back().needs_write ||
            (addresses.back().logical_only && !addresses.back().by_value)) {
            reject(Error::Unsupported, "Uninitialized address duplicated", ins.il_offset);
        }
        if (addresses.back().logical_only && addresses.back().by_value) {
            auto copy = addresses.back();
            copy.depth = height;
            copy.offset = ins.il_offset;
            addresses.push_back(copy);
            return;
        }
    }
    const auto base = height - rule.pop;
    auto begin = addresses.size();
    const LocalAddress* pending = nullptr;
    bool multiple = false;
    const LocalAddress* logical = nullptr;
    bool multiple_logical = false;
    while (begin && addresses[begin - 1].depth >= base) {
        const auto& address = addresses[--begin];
        if (address.needs_write) {
            multiple = pending != nullptr;
            pending = &address;
        } else if (address.logical_only) {
            multiple_logical = logical != nullptr;
            logical = &address;
        }
    }
    if (pending) {
        if (!multiple && !logical && pending->depth == base && rule.bound && input.managed &&
            input.managed->project_local_field &&
            (ins.code == Code::Stfld || ins.code == Code::Ldfld || ins.code == Code::Ldflda)) {
            transfer_field(*pending, addresses, begin, facts, ins, rule, graph, input, remaining);
            return;
        }
        if (pending->path.count) {
            reject(Error::Unsupported, "Uninitialized field address escapes", ins.il_offset);
        }
        // A ctor establishes its receiver on the signature's normal
        // continuation. Emission still requires a proven whole write.
        const auto* call = (ins.code == Code::Call || ins.code == Code::Callvirt) && rule.bound
                         ? &graph.bindings[rule.symbol] : nullptr;
        const bool ctor = call && ins.code == Code::Call && call->constructor &&
                          call->owner.kind == Kind::Value && (signatures || call->writes_receiver);
        const bool cold_pointer = signatures && !pending->by_value &&
                                  (ins.code == Code::ConvU || ins.code == Code::ConvI);
        // Every accepted stind was matched to a full referent width by
        // transfer, including the narrow integral and floating variants.
        const bool full_store = !multiple && !logical && pending->depth == base &&
                                (ins.code == Code::Initobj || rule.managed == ManagedOp::StoreIndirect ||
                                 ctor || cold_pointer);
        const bool direct = ins.code == Code::Call && rule.managed == ManagedOp::Call;
        const bool instance = ins.code == Code::Callvirt && rule.managed == ManagedOp::CallVirt;
        if (!full_store && call && (direct || instance) &&
            input.managed && (input.managed->uses_write_summary
                ? input.managed->uses_write_summary(input.context, *call)
                : input.managed->write_summary != nullptr)) {
            const bool fixed = direct || (input.managed->fixed_instance_call &&
                                           input.managed->fixed_instance_call(input.context, *call));
            const auto apply = fixed ? apply_output_summary : require_virtual_writes;
            if (!apply(addresses, begin, facts, *call, input, base, rule.pop, ins.il_offset, remaining)) {
                reject(Error::Unsupported, "Uninitialized local address escapes", ins.il_offset);
            }
        } else {
            const bool output = !logical && call && call->writes_last_argument &&
                                pending->depth + 1 == height &&
                                !call->parameters.empty() && call->parameters.back().kind == Kind::ByRef;
            if (multiple || (!full_store && !output)) {
                reject(Error::Unsupported, "Uninitialized local address escapes", ins.il_offset);
            }
            facts.write(pending->local);
        }
    } else if (logical) {
        const auto forbid_all = [&]() {
            if (!input.managed || !input.managed->forbid_raw_bytes) {
                reject(Error::Unsupported, "Uninitialized local address escapes", ins.il_offset);
            }
            if (!signatures) {
                for (auto idx = begin; idx < addresses.size(); ++idx) {
                    if (addresses[idx].logical_only) {
                        const auto& loc = input.managed->locals[addresses[idx].local];
                        const auto type = addresses[idx].path.count ? addresses[idx].path.value : loc.type;
                        input.managed->forbid_raw_bytes(input.context, type, ins.il_offset);
                    }
                }
            }
        };
        if (ins.code == Code::Pop ||
            (!multiple_logical && logical->by_value && is_byref_like_box(input, ins, rule, graph))) {
            // Dropping a logical-only value/address or folding a non-allocating
            // byref-like null-check box observes no payload or padding bytes.
        } else if (ins.code == Code::Stloc && !multiple_logical && logical->by_value) {
            if (!input.managed || !input.managed->forbid_raw_bytes) {
                reject(Error::Unsupported, "Uninitialized local address escapes", ins.il_offset);
            }
            if (facts.readable(ins.operand) && !input.managed->regions.empty() && !signatures) {
                const auto& loc = input.managed->locals[logical->local];
                input.managed->forbid_raw_bytes(input.context, loc.type, ins.il_offset);
            }
            facts.write_logical(ins.operand, logical->local, ins.il_offset, remaining);
            addresses.resize(begin);
            return;
        } else if (!multiple_logical && !logical->by_value && logical->depth == base &&
                   !logical->path.count &&
                   (ins.code == Code::Initobj || rule.managed == ManagedOp::StoreIndirect)) {
            facts.write(logical->local);
        } else if (!multiple_logical && logical->depth == base && rule.bound &&
                   !graph.bindings[rule.symbol].service &&
                   graph.bindings[rule.symbol].owner.kind == Kind::Value &&
                   (ins.code == Code::Ldfld ||
                    (!logical->by_value && (ins.code == Code::Stfld || ins.code == Code::Ldflda)))) {
            if (ins.code == Code::Ldflda && graph.bindings[rule.symbol].value.kind == Kind::Value) {
                if (!input.managed || !input.managed->project_local_field) {
                    reject(Error::Unsupported, "Unverified local field projection", ins.il_offset);
                }
                transfer_field(*logical, addresses, begin, facts, ins, rule, graph, input, remaining);
                return;
            }
            if (ins.code == Code::Ldfld && graph.bindings[rule.symbol].value.kind == Kind::Value) {
                const auto& binding = graph.bindings[rule.symbol];
                const auto owner = logical->path.count
                    ? logical->path.value : input.managed->locals[logical->local].type;
                if (!input.managed || !input.managed->project_local_field) {
                    reject(Error::Unsupported, "Unverified local field projection", ins.il_offset);
                }
                const auto path = input.managed->project_local_field(input.context, binding.symbol, owner);
                if (!path.mask() || path.value != binding.value.type) {
                    reject(Error::Unsupported, "No local field coverage", ins.il_offset);
                }
                if (path.padded) {
                    if (!input.managed->forbid_raw_bytes) {
                        reject(Error::Unsupported, "Uninitialized local address escapes", ins.il_offset);
                    }
                    if (!signatures) {
                        input.managed->forbid_raw_bytes(input.context, binding.value.type, ins.il_offset);
                    }
                }
            }
            addresses.resize(begin);
            return;
        } else if ((ins.code == Code::Call || ins.code == Code::Callvirt || ins.code == Code::Newobj) &&
                   rule.bound) {
            const auto& call = graph.bindings[rule.symbol];
            if (call.service || call.host_callback || call.argument_frame ||
                call.returns_typed_reference) {
                reject(Error::Unsupported, "Uninitialized local address escapes", ins.il_offset);
            }
            forbid_all();
        } else if ((ins.code == Code::Ret || ins.code == Code::Starg || ins.code == Code::Stsfld ||
                    ins.code == Code::Stelem || ins.code == Code::Stfld ||
                    rule.managed == ManagedOp::StoreIndirect) &&
                   std::all_of(addresses.begin() + static_cast<std::ptrdiff_t>(begin), addresses.end(),
                               [&](const LocalAddress& a) {
                                   if (!a.logical_only) return true;
                                   if (a.by_value) return true;
                                   return (ins.code == Code::Stfld || rule.managed == ManagedOp::StoreIndirect) &&
                                          a.depth == base;
                               })) {
            forbid_all();
        } else {
            reject(Error::Unsupported, "Uninitialized local address escapes", ins.il_offset);
        }
    }
    addresses.resize(begin);
    if (ins.code == Code::Ldloca && facts.width()) {
        const bool need = !facts.fields_complete(ins.operand);
        addresses.push_back({height, ins.operand, ins.il_offset, need, {},
                             !need && !facts.readable(ins.operand)});
    } else if (ins.code == Code::Stloc) {
        facts.write(ins.operand);
    }
}

Index analyze(Graph& graph, const std::vector<Decoded>& code, Assignments& facts,
              VerifyInput input, std::vector<Stack>& incoming, ValueFlow* flow,
              Stack* verified_locals = nullptr) {
    std::deque<Index> work;
    std::optional<ManagedInput> restricted;
    Stack stack;
    std::vector<LocalAddress> addresses;
    AddressEntries address_entries(graph.blocks.size());
    Index address_source = 0;
    Index remaining = max_analysis_work;
    Index peak = 0;
    const auto propagate = [&](Index destination, Index height) {
        auto& next = graph.blocks[destination];
        const auto offset = code[next.begin].il_offset;
        const bool first = next.height == absent;
        if (!first && next.height != height) {
            reject(Error::BadImage, "Inconsistent stack height at merge", offset);
        }
        if (!addresses.empty() && destination <= address_source) {
            reject(Error::Unsupported, "Pending local address crosses a back edge", offset);
        }
        address_entries.merge(destination, first, addresses, offset, remaining);
        bool changed = facts.merge(destination, first);
        if (input.managed) {
            if (height > input.max_stack || (height != 0 && graph.try_starts[destination])) {
                reject(Error::BadImage, "Invalid protected region entry stack", offset);
            }
            if (height > remaining) {
                reject(Error::LimitExceeded, "Typed merge work exceeded", offset);
            }
            remaining -= height;
            if (flow) {
                changed = flow->merge(destination, first, destination <= address_source,
                                      offset, remaining) || changed;
            }
            auto& old = incoming[destination];
            if (first) {
                old = stack;
            } else {
                for (Index j = 0; j < height; ++j) {
                    const auto common = join(old[j], stack[j], input, offset);
                    changed = changed || !(common == old[j]);
                    old[j] = common;
                }
            }
        }
        next.height = height;
        if (changed && !next.queued) {
            work.push_back(destination);
            next.queued = true;
        }
    };
    propagate(0, 0);
    // Assignment only grows along a path. The entry of the protected
    // region dominates every possible throw, including a failed first
    // store. Retain only immutable facts about stable reference slots.
    const auto seed_handlers = [&](Index index) {
        addresses.clear();
        for (const auto& handler : graph.handlers[index]) {
            if (facts.width() + 1 > remaining) {
                reject(Error::LimitExceeded, "Handler analysis work exceeded",
                       code[graph.blocks[index].begin].il_offset);
            }
            remaining -= facts.width() + 1;
            stack.clear();
            if (handler.exception.kind != Kind::Void) {
                stack.push_back(handler.exception);
                peak = (std::max)(peak, Index{1});
            }
            if (flow) {
                flow->handler(index, stack.size());
            }
            propagate(handler.block, static_cast<Index>(stack.size()));
        }
    };
    Index fallback = 0;
    while (!work.empty() || (!flow && fallback < graph.handlers.size())) {
        if (work.empty()) {
            // Keep structural entries for unreachable protected regions.
            // Only method-entry guarantees apply without a predecessor.
            if (graph.blocks[fallback].height == absent && graph.try_starts[fallback]) {
                facts.enter(0);
                seed_handlers(fallback);
            }
            ++fallback;
            continue;
        }
        const Index index = work.front();
        work.pop_front();
        auto& block = graph.blocks[index];
        block.queued = false;
        // One entry map and two ordinary successors. Charge exceptional
        // edges and additional switch destinations individually below.
        const Index cost = block.end - block.begin + 3 * facts.width();
        if (cost > remaining) {
            reject(Error::LimitExceeded, "Scalar analysis work limit exceeded", code[block.begin].il_offset);
        }
        remaining -= cost;
        facts.enter(index);
        addresses.clear();
        Index height = block.height;
        if (input.managed) {
            if (graph.try_starts[index]) {
                seed_handlers(index);
            }
            stack = incoming[index];
            address_source = index;
            address_entries.enter(index, addresses, code[block.begin].il_offset, remaining);
            if (flow) {
                flow->enter(index);
            }
        }
        bool narrowed = false;
        for (Index i = block.begin; i < block.end; ++i) {
            Rule& rule = graph.rules[i];
            if (input.managed) {
                // CLI local signatures can omit controlled mutability. Each
                // local has one root type throughout the method, including
                // handlers. Restrict that type before checking the store.
                const auto& ins = code[i];
                if (ins.code == Code::Stloc && !stack.empty() && stack.back().readonly_byref &&
                    ins.operand < input.local_count && input.managed->locals[ins.operand].kind == Kind::ByRef &&
                    !input.managed->locals[ins.operand].readonly_byref) {
                    if (!restricted) {
                        restricted.emplace(*input.managed);
                        input.managed = &*restricted;
                    }
                    restricted->locals[ins.operand].readonly_byref = true;
                    narrowed = true;
                }
                const auto* next = (code[i].code == Code::Box ? i + 1 < block.end : i + 1 < code.size())
                    ? &code[i + 1] : nullptr;
                step_managed(graph, rule, code[i], stack, input, next);
                if (code[i].code == Code::ConvU && code[i].prefixes.empty() &&
                    rule.op == Op::ConvU && rule.result.kind == Kind::NativeInt &&
                    i > block.begin && code[i - 1].code == Code::LdcI4 &&
                    code[i - 1].operand == 0 && code[i - 1].prefixes.empty() &&
                    i + 1 < block.end && code[i + 1].prefixes.empty()) {
                    const auto& succ = code[i + 1];
                    ValueType zero_fn{};
                    if (succ.code == Code::Stloc && succ.operand < input.local_count) {
                        zero_fn = input.managed->locals[succ.operand];
                    } else if (succ.code == Code::Starg && succ.operand < input.argument_count) {
                        zero_fn = input.managed->arguments[succ.operand];
                    } else if (succ.code == Code::Ret) {
                        zero_fn = input.managed->result;
                    } else if ((succ.code == Code::Ceq || succ.code == Code::Beq ||
                                succ.code == Code::BneUn) && stack.size() >= 2) {
                        zero_fn = stack[stack.size() - 2];
                    } else if (succ.code == Code::StelemI && stack.size() >= 3 &&
                               stack[stack.size() - 3].kind == Kind::Ref &&
                               stack[stack.size() - 3].type != 0 && input.managed->element) {
                        zero_fn = input.managed->element(input.context, stack[stack.size() - 3].type);
                    } else if (succ.code == Code::StindI && stack.size() >= 2 &&
                               stack[stack.size() - 2].kind == Kind::ByRef &&
                               stack[stack.size() - 2].type != 0 && input.managed->describe) {
                        zero_fn = input.managed->describe(input.context, stack[stack.size() - 2].type);
                    } else if (succ.code == Code::Dup && i + 2 < block.end &&
                               code[i + 2].prefixes.empty()) {
                        const auto& after = code[i + 2];
                        if (after.code == Code::Stloc && after.operand < input.local_count) {
                            zero_fn = input.managed->locals[after.operand];
                        } else if (after.code == Code::Starg && after.operand < input.argument_count) {
                            zero_fn = input.managed->arguments[after.operand];
                        } else if ((after.code == Code::Stfld || after.code == Code::Stsfld) &&
                                   input.managed->bind) {
                            if (const auto op = binding_for(after)) {
                                auto& after_rule = graph.rules[i + 2];
                                if (!after_rule.bound) {
                                    try {
                                        after_rule.symbol = static_cast<Index>(graph.bindings.size());
                                        graph.bindings.push_back(input.managed->bind(
                                            input.context, *op, after.operand, after.il_offset));
                                        after_rule.bound = true;
                                    } catch (Failure& failure) {
                                        if (failure.il_offset == unknown_offset) {
                                            failure.il_offset = after.il_offset;
                                        }
                                        throw;
                                    }
                                }
                                zero_fn = graph.bindings[after_rule.symbol].value;
                            }
                        }
                    } else if ((succ.code == Code::Ldloc || succ.code == Code::Ldarg) &&
                               i + 2 < block.end && code[i + 2].prefixes.empty() &&
                               (code[i + 2].code == Code::Ceq || code[i + 2].code == Code::Beq ||
                                code[i + 2].code == Code::BneUn)) {
                        if (succ.code == Code::Ldloc && succ.operand < input.local_count) {
                            zero_fn = input.managed->locals[succ.operand];
                        } else if (succ.code == Code::Ldarg && succ.operand < input.argument_count) {
                            zero_fn = input.managed->arguments[succ.operand];
                        }
                    } else if ((succ.code == Code::Stfld || succ.code == Code::Stsfld ||
                                succ.code == Code::Calli || succ.code == Code::Call ||
                                succ.code == Code::Callvirt || succ.code == Code::Newobj) &&
                               input.managed->bind) {
                        if (const auto op = binding_for(succ)) {
                            auto& next_rule = graph.rules[i + 1];
                            if (!next_rule.bound) {
                                try {
                                    next_rule.symbol = static_cast<Index>(graph.bindings.size());
                                    graph.bindings.push_back(input.managed->bind(
                                        input.context, *op, succ.operand, succ.il_offset));
                                    next_rule.bound = true;
                                } catch (Failure& failure) {
                                    if (failure.il_offset == unknown_offset) {
                                        failure.il_offset = succ.il_offset;
                                    }
                                    throw;
                                }
                            }
                            const auto& next_binding = graph.bindings[next_rule.symbol];
                            if (succ.code == Code::Calli) {
                                zero_fn = next_binding.owner;
                            } else if (succ.code == Code::Stfld || succ.code == Code::Stsfld) {
                                zero_fn = next_binding.value;
                            } else if (!next_binding.delegate && !next_binding.service &&
                                       !next_binding.parameters.empty()) {
                                zero_fn = next_binding.parameters.back();
                            }
                        }
                    }
                    if (zero_fn.kind == Kind::Function && zero_fn.type != 0 && !zero_fn.readonly_byref) {
                        rule.result = zero_fn;
                        stack.back() = zero_fn;
                    }
                }
                if (rule.managed == ManagedOp::NewDelegate) {
                    if (i == block.begin ||
                        (code[i - 1].code != Code::Ldftn && code[i - 1].code != Code::Ldvirtftn) ||
                        !graph.rules[i - 1].bound) {
                        reject(Error::BadImage, "Delegate creation must follow the method load",
                               code[i].il_offset);
                    }
                    graph.bindings[rule.symbol].function =
                        graph.bindings[graph.rules[i - 1].symbol].symbol;
                }
                if (code[i].code == Code::Localloc) {
                    const Index width = input.managed->local_allocation_width
                        ? input.managed->local_allocation_width(input.context, code[i].il_offset)
                        : (input.managed->primitive &&
                           rule.result.type == input.managed->primitive(input.context, 0x03) ? 2u : 1u);
                    if (!width) {
                        reject(Error::Unsupported, "Unproven stack allocation element width", code[i].il_offset);
                    }
                    if (input.managed->local_buffer_elements) {
                        // The complete shape (including both users of local
                        // zero) was checked before graph construction.
                        if (i != 2 || block.begin != 0 || block.end <= i + 1 ||
                            !(rule.result == input.managed->locals[0]) ||
                            input.managed->local_buffer_elements > UINT32_MAX / width ||
                            input.managed->local_buffer_elements * width != code[0].operand) {
                            reject(Error::Unsupported, "Unproven stack buffer length", code[i].il_offset);
                        }
                    } else if (input.managed->guarded_stack_span) {
                        if (i < 9 || block.begin != i - 6 || i + 2 >= block.end ||
                            code[i - 9].code != Code::Ldloc || code[i - 8].code != Code::LdcI4 ||
                            code[i - 8].operand > INT32_MAX / width ||
                            code[i - 7].code != Code::BgtUn || code[i - 6].code != Code::Ldloc ||
                            code[i - 6].operand != code[i - 9].operand ||
                            code[i - 5].code != Code::Stloc || code[i - 4].code != Code::Ldloc ||
                            code[i - 5].operand != code[i - 4].operand ||
                            code[i - 3].code != Code::LdcI4 || code[i - 3].operand != width ||
                            code[i - 2].code != Code::Mul || code[i - 1].code != Code::ConvU ||
                            code[i + 1].code != Code::Ldloc || code[i + 1].operand != code[i - 4].operand ||
                            code[i + 2].code != Code::Newobj) {
                            reject(Error::Unsupported, "Unproven guarded stack span", code[i].il_offset);
                        }
                    } else {
                        const auto clean_range = [&](Index first_idx, Index last_idx) {
                            for (Index k = first_idx; k <= last_idx; ++k) {
                                if (!code[k].prefixes.empty()) return false;
                            }
                            return true;
                        };
                        const auto matches_width = [&](Index k) {
                            if (code[k].code == Code::LdcI4) {
                                return code[k].operand == width;
                            }
                            if (code[k].code == Code::Sizeof) {
                                return graph.rules[k].bound &&
                                       graph.bindings[graph.rules[k].symbol].symbol == rule.result.type;
                            }
                            return false;
                        };
                        const auto is_i32_var = [&](Index k) {
                            return (code[k].code == Code::Ldloc || code[k].code == Code::Ldarg) &&
                                   graph.rules[k].result.kind == Kind::I32;
                        };
                        const bool shape1 = i >= block.begin + 2 && i + 2 < block.end &&
                            clean_range(i - 2, i + 2) &&
                            code[i - 2].code == Code::LdcI4 && code[i - 1].code == Code::ConvU &&
                            code[i + 1].code == Code::LdcI4 && code[i + 2].code == Code::Newobj &&
                            code[i + 1].operand <= static_cast<Index>(INT32_MAX) / width &&
                            code[i + 1].operand * width == code[i - 2].operand;
                        const bool shape2 = i >= block.begin + 4 && i + 2 < block.end &&
                            clean_range(i - 4, i + 2) &&
                            code[i - 4].code == Code::LdcI4 && code[i - 3].code == Code::ConvU &&
                            matches_width(i - 2) && code[i - 1].code == Code::MulOvfUn &&
                            code[i + 1].code == Code::LdcI4 && code[i + 2].code == Code::Newobj &&
                            code[i + 1].operand <= static_cast<Index>(INT32_MAX) / width &&
                            code[i - 4].operand == code[i + 1].operand;
                        const bool shape3 = width == 1 && i >= block.begin + 2 && i + 2 < block.end &&
                            clean_range(i - 2, i + 2) &&
                            is_i32_var(i - 2) && code[i - 1].code == Code::ConvU &&
                            code[i + 1].code == code[i - 2].code &&
                            code[i + 1].operand == code[i - 2].operand &&
                            code[i + 2].code == Code::Newobj;
                        const bool shape4 = i >= block.begin + 4 && i + 2 < block.end &&
                            clean_range(i - 4, i + 2) &&
                            is_i32_var(i - 4) && code[i - 3].code == Code::ConvU &&
                            matches_width(i - 2) && code[i - 1].code == Code::MulOvfUn &&
                            code[i + 1].code == code[i - 4].code &&
                            code[i + 1].operand == code[i - 4].operand &&
                            code[i + 2].code == Code::Newobj;
                        const Index scoped_n = input.managed->scoped_local_elements
                            ? input.managed->scoped_local_elements(input.context, code[i].il_offset) : 0u;
                        if (scoped_n != 0) {
                            const bool shape5a = i >= block.begin + 2 && i + 1 < block.end &&
                                clean_range(i - 2, i + 1) &&
                                code[i - 2].code == Code::LdcI4 && code[i - 1].code == Code::ConvU &&
                                code[i + 1].code == Code::Stloc &&
                                scoped_n <= static_cast<Index>(INT32_MAX) / width &&
                                scoped_n * width == code[i - 2].operand;
                            const bool shape5b = i >= block.begin + 4 && i + 1 < block.end &&
                                clean_range(i - 4, i + 1) &&
                                code[i - 4].code == Code::LdcI4 && code[i - 3].code == Code::ConvU &&
                                matches_width(i - 2) && code[i - 1].code == Code::MulOvfUn &&
                                code[i + 1].code == Code::Stloc &&
                                code[i - 4].operand == scoped_n &&
                                scoped_n <= static_cast<Index>(INT32_MAX) / width;
                            if ((!shape5a && !shape5b) || code[i + 1].operand >= input.local_count ||
                                !(rule.result == input.managed->locals[code[i + 1].operand])) {
                                reject(Error::Unsupported, "Unproven stack allocation use", code[i].il_offset);
                            }
                        } else if (!shape1 && !shape2 && !shape3 && !shape4) {
                            reject(Error::Unsupported, "Unproven stack allocation use", code[i].il_offset);
                        }
                    }
                }
                if (!input.managed->local_buffer_elements &&
                    i >= block.begin + 2 && code[i - 2].code == Code::Localloc &&
                    !(input.managed->scoped_local_elements &&
                      input.managed->scoped_local_elements(input.context, code[i - 2].il_offset) != 0) &&
                    (rule.pop != 2 || !rule.bound || rule.result.kind != Kind::Value ||
                     graph.bindings[rule.symbol].parameters.front().kind != Kind::ByRef ||
                     graph.bindings[rule.symbol].parameters.front().type != graph.rules[i - 2].result.type ||
                     graph.bindings[rule.symbol].parameters.back().kind != Kind::I32)) {
                    reject(Error::Unsupported, "Unproven stack allocation constructor", code[i].il_offset);
                }
                if (flow) {
                    if (code[i].code == Code::Switch) {
                        graph.switches[index].selector = flow->selector();
                    }
                    flow->step(i, graph, code[i], input, remaining);
                }
                if (rule.op == Op::Managed && rule.managed == ManagedOp::NewObject) {
                    // Constructor receives the new instance ahead of the
                    // explicit arguments, then returns it in the first slot.
                    peak = (std::max)(peak, height + 1);
                }
            } else if (needs_binding(rule.op) && !rule.bound) {
                resolve(rule, code[i], input);
            }
            if (height < rule.pop || (is_return(rule.op) && height != rule.pop)) {
                reject(Error::BadImage, "Invalid scalar evaluation stack", code[i].il_offset);
            }
            const bool next_is_field = i + 1 < block.end && code[i + 1].code == Code::Ldfld;
            update_assignment(addresses, facts, code[i], rule, graph, height, input, remaining,
                              next_is_field);
            height = (rule.clear_stack ? 0 : height - rule.pop) + rule.push;
            if (height > input.max_stack) {
                reject(Error::BadImage, "Declared MaxStack exceeded", code[i].il_offset);
            }
            peak = (std::max)(peak, height);
        }
        if (narrowed) {
            // A backedge need not carry any stack values. Revisit even
            // blocks with unchanged entry stacks and assignment facts.
            if (graph.blocks.size() > remaining) {
                reject(Error::LimitExceeded, "Local permission work exceeded", code[block.begin].il_offset);
            }
            remaining -= static_cast<Index>(graph.blocks.size());
            for (Index i = 0; i < graph.blocks.size(); ++i) {
                auto& prior = graph.blocks[i];
                if (prior.height != absent && !prior.queued) {
                    work.push_back(i);
                    prior.queued = true;
                }
            }
        }
        const auto pending = std::find_if(addresses.begin(), addresses.end(),
                                          [](const LocalAddress& a) { return a.needs_write || a.logical_only; });
        if (pending == addresses.end()) {
            addresses.clear();
        } else if (!input.managed || addresses.back().depth >= height ||
                   std::any_of(addresses.begin(), addresses.end(),
                               [](const LocalAddress& a) { return a.path.count != 0; })) {
            reject(Error::Unsupported, "Uninitialized local address crosses block", pending->offset);
        }
        const auto* proof = flow ? flow->proof(block.end - 1) : nullptr;
        if (block.target != absent && (!proof || proof->taken)) {
            propagate(block.target, height);
        }
        if (code[block.end - 1].code == Code::Switch) {
            const auto& table = graph.switches[index];
            // A widened predecessor revokes the selector and re-opens every
            // destination, including the original default fallthrough.
            if (table.selector && *table.selector < table.targets.size()) {
                propagate(table.targets[*table.selector], height);
                continue;
            }
            if (!table.selector) {
                for (const auto destination : table.targets) {
                    if (facts.width() + 1 > remaining) {
                        reject(Error::LimitExceeded, "Switch analysis work exceeded",
                               code[block.end - 1].il_offset);
                    }
                    remaining -= facts.width() + 1;
                    propagate(destination, height);
                }
            }
        }
        if (!terminal(code[block.end - 1].code) && (!proof || !proof->taken)) {
            if (index + 1 == graph.blocks.size()) {
                reject(Error::BadImage, "Control falls past method end", code.back().il_offset);
            }
            propagate(index + 1, height);
        }
    }
    if (verified_locals && input.managed) {
        *verified_locals = restricted ? std::move(restricted->locals) : input.managed->locals;
    }
    return peak;
}

// A constant predicate is evidence about execution only. Check both arms,
// including join types and stack height, before trusting any branch proof.
// This is the same transfer engine without value facts or executable bindings.
void check_unfolded(Graph& graph, const std::vector<Decoded>& code, VerifyInput input) {
    if (!input.managed || (graph.handlers.empty() && graph.switches.empty() &&
        !std::any_of(graph.rules.begin(), graph.rules.end(),
                     [](const Rule& r) { return r.branches && r.pop; }))) {
        return;
    }
    auto signature = *input.managed;
    signature.checking_signatures = true;
    if (signature.bind_signature) {
        signature.bind = signature.bind_signature;
    }
    input.managed = &signature;
    Assignments facts(input, graph.blocks.size());
    std::vector<Stack> entries(graph.blocks.size());
    analyze(graph, code, facts, input, entries, nullptr);
    for (Index i = 0; i < graph.blocks.size(); ++i) {
        auto& block = graph.blocks[i];
        if (block.height == absent) {
            continue;
        }
        for (Index j = block.begin; j < block.end; ++j) {
            const auto& ins = code[j];
            const auto old = graph.rules[j];
            graph.rules[j] = classify(ins, input);
            // A shared resolver has already produced the full binding.
            if (!signature.bind_signature && old.bound &&
                !(ins.code == Code::Call && !ins.prefixes.empty())) {
                graph.rules[j].symbol = old.symbol;
                graph.rules[j].bound = true;
            }
        }
        block.height = absent;
    }
    if (signature.bind_signature) {
        graph.bindings.clear();
    }
}

// Derive strictly caller-independent closed-instantiation conditional branch
// decisions on an isolated Graph copy so dead generic-specialization arms are
// not explored by borrow-return verification. Every decision is later
// re-confirmed against the executable ValueFlow pass.
std::vector<std::int8_t> closed_borrow_branches(const Graph& graph, const std::vector<Decoded>& code,
                                                VerifyInput input) {
    if (!input.managed ||
        !std::any_of(graph.rules.begin(), graph.rules.end(),
                     [](const Rule& r) { return r.branches && r.pop; })) {
        return {};
    }
    auto closed = *input.managed;
    closed.checking_signatures = true;
    if (closed.bind_signature) {
        closed.bind = closed.bind_signature;
    }
    closed.argument_facts.clear();
    closed.field_step = nullptr;
    closed.fold_call = closed.fold_closed_call;
    input.managed = &closed;

    auto local = graph;
    Assignments facts(input, local.blocks.size());
    std::vector<Stack> entries(local.blocks.size());
    ValueFlow flow(input, code, local.blocks.size());
    (void)analyze(local, code, facts, input, entries, &flow);

    std::vector<std::int8_t> decisions;
    for (const auto& block : local.blocks) {
        if (block.height == absent) {
            continue;
        }
        for (Index i = block.begin; i < block.end; ++i) {
            const auto op = code[i].code;
            const bool cond = op == Code::Brtrue || op == Code::Brfalse ||
                              (op >= Code::Beq && op <= Code::BltUn);
            if (!cond) {
                continue;
            }
            const auto* proof = flow.proof(i);
            if (!proof) {
                continue;
            }
            if (branch_taken(proof->op, proof->left, proof->right) != proof->taken) {
                reject(Error::InternalError, "Unstable closed borrow branch proof", code[i].il_offset);
            }
            if (decisions.empty()) {
                decisions.assign(code.size(), -1);
            }
            decisions[i] = proof->taken ? 1 : 0;
        }
    }
    return decisions;
}

ir::Instruction lower(const Decoded& ins, const Rule& rule, Index base, Index locals, Index target) {
    // base is the first consumed slot (or the next free slot for a push).
    // Unary and binary results safely reuse it after both sources are read.
    ir::Instruction out{rule.op, 0, 0, 0, ins.il_offset};
    if (rule.branches) {
        out.x = rule.pop >= 1 ? base : 0;
        out.y = rule.pop == 2 ? base + 1 : 0;
        out.z = target;
    } else if (rule.op == Op::Move || rule.op == Op::Move64 ||
               ins.code == Code::Ldloc || ins.code == Code::Ldarg) {
        const bool local = ins.code == Code::Stloc || ins.code == Code::Ldloc;
        const Index slot = (local ? locals : 0) + ins.operand;
        if (ins.code == Code::Dup) {
            out.y = base + rule.pop - 1;
            out.x = out.y + 1;
        } else {
            out.x = rule.push ? base : slot;
            out.y = rule.push ? slot : base;
        }
    } else if (rule.op == Op::ConstI32 || rule.op == Op::ConstI64 ||
               rule.op == Op::ConstF32 || rule.op == Op::ConstF64) {
        out.x = base;
        out.y = ins.operand;
        out.z = ins.high;
    } else if (rule.op == Op::Ret) {
        out.x = base;
    } else if (needs_binding(rule.op)) {
        out.x = base;
        out.y = rule.symbol;
        out.z = rule.op == Op::Call ? rule.pop : 0;
    } else if (rule.op != Op::Nop && rule.op != Op::RetVoid) {
        out.x = base;
        out.y = base;
        out.z = rule.pop == 2 ? base + 1 : 0;
    }
    return out;
}

void append_roots(std::vector<ir::Root>& roots, const Stack& types, Index first) {
    for (const auto type : types) {
        if (type.kind == Kind::Ref || type.kind == Kind::ByRef || type.kind == Kind::Value ||
            type.kind == Kind::Resource || type.kind == Kind::TypedRef) {
            roots.push_back({first, type});
        }
        ++first;
    }
}

// The caller retains arguments and addressable locals. Only the active
// evaluation prefix is published: a consumed slot can already contain an
// unrelated integer by the next managed operation.
ir::Instruction lower_site(const Decoded& ins, const Rule& rule, Index base,
                           ir::CheckedMethod& method, Graph& graph, const Stack& stack,
                           const ManagedInput& input, Index& remaining) {
    ir::ManagedSite site{};
    site.op = rule.managed;
    site.il_offset = ins.il_offset;
    site.source = base;
    site.count = rule.pop;
    site.result = rule.result;
    site.destination = rule.push ? base : 0;
    if (rule.bound) {
        site.binding = std::move(graph.bindings[rule.symbol]);
    }
    if (site.op == ManagedOp::Return && input.result.kind == Kind::I32) {
        site.binding.value = input.result;
    }
    if (site.op == ManagedOp::CopyBlock || site.op == ManagedOp::InitBlock) {
        site.binding.value = stack.back();
    }
    if (!ins.prefixes.empty()) {
        const auto prefix = ins.prefixes.front();
        if (prefix.code == Code::Unaligned) {
            site.binding.unaligned = static_cast<std::uint8_t>(prefix.operand);
        } else if (prefix.code == Code::Readonly) {
            site.binding.readonly_element = true;
        }
    }
    const auto frame = method.argument_count + method.local_count;
    if (frame + stack.size() > remaining) {
        reject(Error::LimitExceeded, "Root map work exceeded", ins.il_offset);
    }
    remaining -= frame + static_cast<Index>(stack.size());
    append_roots(site.roots, input.arguments, 0);
    append_roots(site.roots, method.locals, method.argument_count);
    append_roots(site.roots, stack, frame);

    if (ins.code == Code::Ldloc || ins.code == Code::Ldloca ||
        ins.code == Code::Ldarg || ins.code == Code::Ldarga) {
        const bool local = ins.code == Code::Ldloc || ins.code == Code::Ldloca;
        site.source = ins.operand + (local ? method.argument_count : 0);
        site.count = 1;
    } else if (ins.code == Code::Stloc || ins.code == Code::Starg) {
        const bool local = ins.code == Code::Stloc;
        site.destination = ins.operand + (local ? method.argument_count : 0);
        site.result = local ? method.locals[ins.operand] : input.arguments[ins.operand];
    } else if (ins.code == Code::Jmp) {
        site.source = 0;
        site.count = method.argument_count;
    } else if (ins.code == Code::Dup) {
        site.source = base - 1;
        site.count = 1;
    } else if (ins.code == Code::Leave) {
        site.binding.symbol = ins.operand;
        site.source = 0;
    } else if (ins.code == Code::Switch) {
        site.switch_targets = ins.targets;
        site.switch_fallthrough = ins.next_offset;
    } else if (site.count == 0 && site.op != ManagedOp::Call && site.op != ManagedOp::NewObject) {
        site.source = 0;
    }
    const ir::Instruction output{Op::Managed, site.source, static_cast<Index>(method.sites.size()),
                                 site.count, ins.il_offset};
    method.sites.push_back(std::move(site));
    return output;
}

}  // namespace

ir::CheckedMethod verify(VerifyInput input, BorrowReview* review) {
    if (input.argument_count > UINT16_MAX || input.local_count > UINT16_MAX ||
        input.max_stack > UINT16_MAX) {
        throw Failure{Error::LimitExceeded, "Scalar method dimensions exceed limits"};
    }
    if (input.managed &&
        (input.managed->checking_signatures ||
         input.managed->arguments.size() != input.argument_count ||
         input.managed->locals.size() != input.local_count ||
         (input.managed->result.kind != Kind::Void) != input.returns_value)) {
        throw Failure{Error::BadImage, "Inconsistent method signature"};
    }
    if (input.managed) {
        const auto invalid = [](ValueType type) {
            return type.readonly_byref && (type.kind != Kind::ByRef || !type.type);
        };
        const auto& signature = *input.managed;
        if (invalid(signature.result) ||
            std::any_of(signature.arguments.begin(), signature.arguments.end(), invalid) ||
            std::any_of(signature.locals.begin(), signature.locals.end(), invalid)) {
            reject(Error::BadImage, "Controlled mutability requires a typed managed address", 0);
        }
    }
    const auto code = decode(input.il);
    if (input.managed && input.managed->local_buffer_elements) {
        const auto& m = *input.managed;
        const Code pattern[] = {
            Code::LdcI4, Code::ConvU, Code::Localloc, Code::Stloc,
            Code::Ldarg, Code::Ldarg, Code::Ldloc, Code::LdcI4, Code::Call,
            Code::LdcI4, Code::Ble, Code::Ldloc, Code::Call, Code::Ret, Code::Ldnull, Code::Ret
        };
        if (code.size() != 16 || m.local_buffer_elements > INT32_MAX / 2 ||
            input.argument_count != 2 || input.local_count != 1 || !m.regions.empty() ||
            m.locals[0].kind != Kind::ByRef || m.result.kind != Kind::Ref ||
            code[4].operand || code[5].operand != 1 ||
            code[7].operand != m.local_buffer_elements || code[9].operand ||
            code[10].operand != code[14].il_offset) {
            reject(Error::Unsupported, "Invalid fixed local buffer flow", 0);
        }
        for (Index i = 0; i < code.size(); ++i) {
            if (code[i].code != pattern[i] || !code[i].prefixes.empty()) {
                reject(Error::Unsupported, "Unexpected fixed buffer use", code[i].il_offset);
            }
        }
    }
    if (input.managed && input.managed->returns_readonly_field_address) {
        const auto& m = *input.managed;
        if (m.arguments.size() != 1 || m.arguments[0].kind != Kind::Ref || !m.arguments[0].type ||
            m.result.kind != Kind::ByRef || !m.result.type || !m.primitive ||
            m.result.type != m.primitive(input.context, 0x03) || input.local_count ||
            !m.regions.empty() || code.size() != 3 || code[0].code != Code::Ldarg ||
            code[0].operand != 0 || code[1].code != Code::Ldflda || code[2].code != Code::Ret) {
            reject(Error::Unsupported, "Invalid read-only field address return", 0);
        }
    }
    if (input.managed && input.managed->returns_indexed_borrow) {
        // A length check and a nonreturning throw helper precede the
        // indexed reference. No store or call can replace the owner.
        const auto& m = *input.managed;
        if (code.size() != 11 || m.arguments.size() != 2 || input.local_count || !m.regions.empty() ||
            m.arguments[0].kind != Kind::ByRef || m.arguments[1].kind != Kind::I32 ||
            m.result.kind != Kind::ByRef || code[0].code != Code::Ldarg || code[0].operand != 1 ||
            code[1].code != Code::Ldarg || code[1].operand != 0 || code[2].code != Code::Ldfld ||
            code[3].code != Code::BltUn || code[3].operand != code[5].il_offset ||
            code[4].code != Code::Call || code[5].code != Code::Ldarg || code[5].operand ||
            code[6].code != Code::Ldfld || code[7].code != Code::Ldarg || code[7].operand != 1 ||
            code[8].code != Code::ConvU || code[9].code != Code::Call || code[10].code != Code::Ret) {
            reject(Error::Unsupported, "Invalid indexed borrow return shape", 0);
        }
    }
    if (input.managed && input.managed->returns_borrowed_argument) {
        const auto& m = *input.managed;
        const bool direct = code.size() == 3 && m.arguments.size() == 1;
        const bool indexed = code.size() == 5 && m.arguments.size() == 2 &&
                             m.arguments[1].kind == Kind::I32 && code[2].code == Code::Ldarg &&
                             code[2].operand == 1 && code[3].code == Code::Call;
        if ((!direct && !indexed) || input.local_count || !m.regions.empty() ||
            m.arguments[0].kind != Kind::ByRef || m.result.kind != Kind::ByRef ||
            code[0].code != Code::Ldarg || code[0].operand != 0 ||
            code[1].code != Code::Call || code.back().code != Code::Ret ||
            !code[1].prefixes.empty() || (indexed && !code[3].prefixes.empty())) {
            reject(Error::Unsupported, "Invalid borrowed argument return shape", 0);
        }
    }
    if (input.managed && input.managed->returns_borrowed_field &&
        (input.argument_count != 1 || input.managed->arguments.front().kind != Kind::Value ||
         input.managed->result.kind != Kind::ByRef || input.local_count ||
         !input.managed->regions.empty() || code.size() != 3 ||
         code[0].code != Code::Ldarga || code[0].operand != 0 ||
         code[1].code != Code::Ldfld || code[2].code != Code::Ret)) {
        reject(Error::Unsupported, "Invalid borrowed field return shape", 0);
    }
    auto graph = build_graph(code, input);
    check_unfolded(graph, code, input);
    std::vector<std::int8_t> closed_branches;
    if (input.managed && input.managed->verify_borrow_return) {
        closed_branches = closed_borrow_branches(graph, code, input);
        const auto origins = verify_borrow_return(input, code, review,
                                                  closed_branches.empty() ? nullptr : &closed_branches);
        if (review) review->origins = origins;
    }
    Assignments facts(input, graph.blocks.size());
    std::vector<Stack> incoming(input.managed ? graph.blocks.size() : 0);
    ValueFlow flow(input, code, graph.blocks.size());
    ir::CheckedMethod result;
    const Index peak = analyze(graph, code, facts, input, incoming, input.managed ? &flow : nullptr,
                               &result.locals);
    if (!closed_branches.empty()) {
        for (const auto& block : graph.blocks) {
            if (block.height == absent) {
                continue;
            }
            for (Index i = block.begin; i < block.end; ++i) {
                if (closed_branches[i] < 0) {
                    continue;
                }
                const auto* proof = flow.proof(i);
                if (!proof || (proof->taken ? 1 : 0) != closed_branches[i]) {
                    reject(Error::InternalError, "Closed borrow branch proof was not preserved",
                           code[i].il_offset);
                }
            }
        }
    }
    result.argument_count = input.argument_count;
    result.local_count = input.local_count;
    result.init_locals = input.init_locals;
    result.returns_value = input.returns_value;
    if (input.managed) {
        // The structural pass checked every handler. Only verified try
        // entries admit outside paths. Preserve order and original offsets.
        for (Index i = 0; i < graph.region_entries.size(); ++i) {
            if (graph.blocks[graph.region_entries[i]].height != absent) {
                result.regions.push_back(input.managed->regions[i]);
            }
        }
    }
    const Index stack = input.argument_count + input.local_count;
    result.slot_count = stack + peak;

    // Elide unreachable blocks only after checking the complete IL stream.
    // Give every reachable operation an index before fixing forward branches.
    Index size = 0;
    for (auto& block : graph.blocks) {
        if (block.height != absent) {
            block.output = size;
            const Index count = block.end - block.begin;
            result.blocks.push_back({size, count, block.height});
            size += count;
        }
    }
    result.instructions.reserve(size);
    Index remaining = max_analysis_work;
    Stack values;
    for (Index index = 0; index < graph.blocks.size(); ++index) {
        const auto& block = graph.blocks[index];
        if (block.height == absent) {
            continue;
        }
        const Index target = block.target == absent ? 0 : graph.blocks[block.target].output;
        Index height = block.height;
        if (input.managed) {
            values = incoming[index];
        }
        for (Index i = block.begin; i < block.end; ++i) {
            const auto& rule = graph.rules[i];
            height -= rule.pop;
            // Reject entries into the middle of a delegate binding sequence.
            if (rule.managed == ManagedOp::NewDelegate) {
                if (i == block.begin ||
                    (code[i - 1].code != Code::Ldftn && code[i - 1].code != Code::Ldvirtftn)) {
                    reject(Error::BadImage, "Delegate creation must follow the method load", code[i].il_offset);
                }
            }
            if (rule.managed == ManagedOp::LoadVirtualFunction &&
                (i == block.begin || code[i - 1].code != Code::Dup || i + 1 == block.end ||
                 graph.rules[i + 1].managed != ManagedOp::NewDelegate)) {
                reject(Error::BadImage, "Invalid virtual delegate sequence", code[i].il_offset);
            }
            if (rule.managed == ManagedOp::LoadFunction &&
                !(rule.result.kind == Kind::Function && rule.result.type != 0) &&
                (i + 1 == block.end || (graph.rules[i + 1].managed != ManagedOp::NewDelegate &&
                 code[i + 1].code != Code::Stloc && code[i + 1].code != Code::Calli))) {
                reject(Error::Unsupported, "Unsupported function pointer consumer", code[i].il_offset);
            }
            if (is_byref_like_box(input, code[i], rule, graph)) {
                const auto* next_proof = i + 1 < block.end ? flow.proof(i + 1) : nullptr;
                if (rule.op != Op::Nop || !next_proof ||
                    (code[i + 1].code != Code::Brfalse && code[i + 1].code != Code::Brtrue) ||
                    next_proof->taken != (code[i + 1].code == Code::Brtrue)) {
                    reject(Error::InternalError, "Unfolded byref-like box escaped verification",
                           code[i].il_offset);
                }
            }
            if (const auto* proof = flow.proof(i)) {
                if (branch_taken(proof->op, proof->left, proof->right) != proof->taken) {
                    reject(Error::InternalError, "Unstable branch proof", code[i].il_offset);
                }
                result.proofs.push_back(*proof);
                result.instructions.push_back({proof->taken ? Op::Br : Op::Nop,
                                               0, 0, proof->taken ? target : 0, code[i].il_offset});
            } else if (rule.op == Op::Managed) {
                result.instructions.push_back(lower_site(code[i], rule, stack + height, result,
                                                         graph, values, *input.managed, remaining));
                result.sites.back().input_facts = flow.take_arguments(i);
                if (code[i].code == Code::Switch && graph.switches[index].selector) {
                    result.sites.back().switch_selector = *graph.switches[index].selector;
                }
            } else {
                result.instructions.push_back(lower(code[i], rule, stack + height,
                                                    input.argument_count, target));
            }
            if (rule.clear_stack) {
                height = 0;
            }
            if (input.managed) {
                values.resize(height);
                if (rule.push) {
                    values.push_back(rule.result);
                }
            }
            height += rule.push;
        }
    }
    if (input.managed) {
        refine_field_arguments(code, result, input.managed->exclusive_owner);
    }
    return result;
}

}  // namespace novaclr::il
