#include "ir/program.h"

#include "ir/intrinsic.h"
#include "metadata/linked_member.h"
#include "metadata/public_type_access.h"
#include "metadata/pe.h"
#include "metadata/tables.h"
#include "metadata/type_spec.h"

#include <algorithm>
#include <limits>
#include <map>
#include <unordered_map>
#include <utility>

namespace novaclr::ir {
namespace {

using metadata::Image;
using metadata::Method;

constexpr uint32_t unknown = std::numeric_limits<uint32_t>::max();
// Bound temporary decoding storage as well as the published call graph.
constexpr size_t max_program_il_bytes = 1024 * 1024;
constexpr uint32_t max_variable_count = 65536;
// A method without InitLocals can need a second visit after an earlier join
// loses an assignment. Bound the per-method bit matrix and graph-wide work.
constexpr size_t max_assignment_words = 1024 * 1024;
constexpr size_t max_assignment_work = 16 * 1024 * 1024;

[[noreturn]] void fail(const Method& method, uint32_t offset, int32_t status, const char* reason) {
    throw Error{status, method.token, offset, reason};
}

enum class Effect {
    None, Load, Store, Constant, Dup, Pop, Unary, Binary, Jump, Test, Compare, Switch, Call, Return, Static,
    Address, LoadIndirect, StoreIndirect
};

struct Decoded {
    uint32_t offset;
    Effect effect;
    Op op;
    uint32_t operand = 0;
    uint32_t high = 0;
    bool is_float = false;
};

bool shift_operation(Op op) {
    return op == Op::Shl || op == Op::Shr || op == Op::ShrUn;
}

bool single_target(Effect effect) {
    return effect == Effect::Jump || effect == Effect::Test || effect == Effect::Compare;
}

// All physical registers in this IR are I32. The only changing variable
// fact is definite assignment. Keep one bit per local at each block entry
// only when a method opts out of zero-initialization. Parameters are defined
// on entry and never participate in this intersection.
class LocalAssignments {
public:
    LocalAssignments(const Method& method, size_t block_count, size_t& budget)
        : method_(method), budget_(budget) {
        if (!method.local_count || method.init_locals) {
            return;
        }
        const size_t words = (method.local_count + 63u) / 64u;
        if (block_count > max_assignment_words / words) {
            fail(method, 0, 7, "IR local assignment storage limit");
        }
        spend(block_count * words, 0);
        current_.resize(words);
        entries_.resize(block_count * words);
        states_.resize(block_count);
    }

    bool merge(uint32_t index, bool first, uint32_t il) {
        if (current_.empty()) {
            return first;
        }
        spend(current_.size(), il);
        auto* target = entries_.data() + index * current_.size();
        bool changed = first;
        for (size_t i = 0; i < current_.size(); ++i) {
            const uint64_t joined = first ? current_[i] : target[i] & current_[i];
            changed |= target[i] != joined;
            target[i] = joined;
        }
        auto& state = states_[index];
        if (!changed || state.queued) {
            return false;
        }
        state.queued = true;
        return true;
    }

    // A changed incoming assignment set cannot alter stack height, register
    // selection or the bound call target. Never repeat linker callbacks.
    bool begin(uint32_t index, const Block& block, uint32_t il, uint32_t& height) {
        if (current_.empty()) {
            return true;
        }
        spend(current_.size() + block.end - block.begin, il);
        const auto* source = entries_.data() + index * current_.size();
        std::copy_n(source, current_.size(), current_.data());
        auto& state = states_[index];
        state.queued = false;
        if (state.exit_height == unknown) {
            return true;
        }
        height = state.exit_height;
        return false;
    }

    void transfer(const Decoded& d) {
        if (current_.empty()) {
            return;
        }
        if (d.effect == Effect::Address && d.op == Op::LoadLocalAddr &&
            d.operand >= method_.parameter_count) {
            fail(method_, d.offset, 5, "ldloca requires init_locals");
        }
        if ((d.effect != Effect::Load && d.effect != Effect::Store) ||
            d.operand < method_.parameter_count) {
            return;
        }
        const uint32_t local = d.operand - method_.parameter_count;
        auto& word = current_[local / 64];
        const uint64_t mask = uint64_t{1} << (local % 64);
        if (d.effect == Effect::Store) {
            word |= mask;
        } else if (!(word & mask)) {
            fail(method_, d.offset, 5, "read of unassigned IL local");
        }
    }

    void finish(uint32_t index, uint32_t height) {
        if (!current_.empty()) {
            states_[index].exit_height = height;
        }
    }

private:
    void spend(size_t work, uint32_t il) {
        if (work > budget_) {
            fail(method_, il, 7, "IR local assignment work limit");
        }
        budget_ -= work;
    }

    struct State {
        uint32_t exit_height = unknown;
        bool queued = false;
    };
    const Method& method_;
    size_t& budget_;
    std::vector<uint64_t> current_;
    std::vector<uint64_t> entries_;
    std::vector<State> states_;
};

// Sparse stack facts, ordered by slot. A join must preserve CLI width and
// a common reconstruction rule on both targets. No execution path can
// publish a high word to an I4 consumer. No method without wide values
// allocates block facts. Bound storage and repeated switch-edge lookups.
class WideStack {
public:
    WideStack(const Method& method, size_t& budget, bool materialize, bool native_pairs)
        : method_(method), budget_(budget), materialize_(materialize), native_pairs_(native_pairs) {}

    void merge(uint32_t block, bool first, uint32_t il, uint32_t height,
               bool candidate, Instruction* producer) {
        if (!emitting_) return;
        // All incoming paths must have written both words and every lower
        // stack slot must retain its original reconstruction rule.
        const auto it = first ? entries_.end() : entries_.find(block);
        const bool complete = candidate && !current_.empty() && current_.back().slot + 1 == height &&
                              materialize_input(producer);
        if (first) {
            if (current_.empty()) return;
            if (current_.size() > remaining_slots_) fail(method_, il, 7, "wide stack storage limit");
            remaining_slots_ -= current_.size();
            spend(il);
            entries_.emplace(block, Entry{current_, complete});
            return;
        }
        if (it == entries_.end()) {
            if (current_.empty()) return;
        } else {
            spend(il);
            auto& entry = it->second;
            if (current_ == entry.values) {
                entry.complete &= complete;
                return;
            }
            if (complete && entry.complete && current_.size() == entry.values.size() &&
                std::equal(current_.begin(), current_.end() - 1, entry.values.begin())) {
                entry.values.back().kind = Extension::Pair64;
                entry.mixed = true;
                // A longer arm may arrive after lowering. Only the selected
                // operand changes. Preserve the other proof and checked opcode.
                if (auto* consumer = entry.consumer) {
                    if (consumer->op == Op::StoreWideLocal) {
                        consumer->immediate = static_cast<uint32_t>(Extension::Pair64);
                    } else {
                        const auto bits = consumer->immediate;
                        const auto left = static_cast<Extension>((bits >> 16) & 0xffu);
                        const auto right = static_cast<Extension>(bits >> 24);
                        consumer->immediate = wide_operands(entry.left ? Extension::Pair64 : left,
                                                            entry.left ? right : Extension::Pair64, bits & 0xffu);
                    }
                }
                return;
            }
        }
        fail(method_, il, 5, "incompatible wide stack at join");
    }

    // Assignment analysis can revisit a block. Stack types are invariant
    // and the original lowering already checked its successors.
    void begin(uint32_t block, bool emit) {
        emitting_ = emit;
        if (!emit) return;
        current_.clear();
        const auto it = entries_.find(block);
        if (it != entries_.end()) {
            current_ = it->second.values;
            if (it->second.complete) pending_ = &it->second;
        }
    }

    // The first consumer must be verified in this block. An unsupported
    // use or an intervening edge cannot carry a mixed proof any farther.
    void finish(uint32_t il) {
        if (!pending_) return;
        if (pending_->mixed) fail(method_, il, 5, "incompatible wide stack at join");
        pending_->complete = false;
        pending_ = nullptr;
    }

    uint32_t high_words() const noexcept { return high_words_; }

    void push_pair(uint32_t slot, uint32_t il, Extension kind = Extension::Pair64) {
        record(slot, kind, il);
    }

    void push_byref(uint32_t slot, uint32_t il, uint8_t element_type, bool read_only) {
        current_.push_back({slot, Extension::ByRef, il, element_type, read_only});
    }

    void consume_byref_local_store(uint32_t slot, const Decoded& d, uint8_t expected_elem,
                                   bool& stored_readonly) {
        if (pending_ && slot <= pending_->values.back().slot) {
            finish(d.offset);
        }
        const auto v = take_value(slot);
        if (v.kind != Extension::ByRef || v.byref_elem != expected_elem) {
            fail(method_, d.offset, 5, "incompatible byref local store");
        }
        stored_readonly = v.byref_readonly;
    }

    void consume_load_ind(uint32_t slot, const Decoded& d, Instruction& ins) {
        if (pending_ && slot <= pending_->values.back().slot) {
            finish(d.offset);
        }
        const auto addr = take_value(slot);
        if (addr.kind != Extension::ByRef) {
            fail(method_, d.offset, 5, "ldind requires managed byref");
        }
        using metadata::ElementType;
        const auto elem = static_cast<ElementType>(addr.byref_elem);
        Extension result_ext = Extension::None;
        bool ok = false;
        switch (d.operand) {
        case 0x46: ok = elem == ElementType::I1; break;
        case 0x47: ok = elem == ElementType::U1 || elem == ElementType::Boolean; break;
        case 0x48: ok = elem == ElementType::I2; break;
        case 0x49: ok = elem == ElementType::U2 || elem == ElementType::Char; break;
        case 0x4a: case 0x4b: ok = elem == ElementType::I4 || elem == ElementType::U4; break;
        case 0x4c: ok = elem == ElementType::I8 || elem == ElementType::U8; result_ext = Extension::Pair64; break;
        case 0x4d: ok = elem == ElementType::NativeInt || elem == ElementType::NativeUInt; result_ext = Extension::PairNative; break;
        case 0x4e: ok = elem == ElementType::R4; result_ext = Extension::Float32; break;
        case 0x4f: ok = elem == ElementType::R8; result_ext = Extension::Float64; break;
        default: break;
        }
        if (!ok) {
            fail(method_, d.offset, 5, "incompatible ldind element type");
        }
        ins.target = addr.byref_elem;
        ins.immediate = d.operand;
        if (result_ext != Extension::None) {
            record(slot, result_ext, d.offset);
        }
    }

    void consume_store_ind(uint32_t slot, const Decoded& d, Instruction& ins) {
        if (pending_ && slot <= pending_->values.back().slot) {
            finish(d.offset);
        }
        const auto val = take_value(slot + 1);
        const auto addr = take_value(slot);
        if (addr.kind != Extension::ByRef) {
            fail(method_, d.offset, 5, "stind requires managed byref");
        }
        if (addr.byref_readonly) {
            fail(method_, d.offset, 5, "stind into readonly byref");
        }
        if (val.kind == Extension::ByRef) {
            fail(method_, d.offset, 5, "cannot store byref indirectly");
        }
        using metadata::ElementType;
        const auto elem = static_cast<ElementType>(addr.byref_elem);
        bool ok = false;
        switch (d.operand) {
        case 0x52:
            ok = (elem == ElementType::I1 || elem == ElementType::U1 || elem == ElementType::Boolean) &&
                 val.kind == Extension::None;
            break;
        case 0x53:
            ok = (elem == ElementType::I2 || elem == ElementType::U2 || elem == ElementType::Char) &&
                 val.kind == Extension::None;
            break;
        case 0x54:
            ok = (elem == ElementType::I4 || elem == ElementType::U4) && val.kind == Extension::None;
            break;
        case 0x55:
            ok = (elem == ElementType::I8 || elem == ElementType::U8) &&
                 val.kind != Extension::None && !native_width(val.kind) && !floating(val.kind);
            break;
        case 0xdf:
            ok = (elem == ElementType::NativeInt || elem == ElementType::NativeUInt) &&
                 native_width(val.kind);
            break;
        case 0x56:
            ok = elem == ElementType::R4 && val.kind == Extension::Float32;
            break;
        case 0x57:
            ok = elem == ElementType::R8 && val.kind == Extension::Float64;
            break;
        default: break;
        }
        if (!ok) {
            fail(method_, d.offset, 5, "incompatible stind operand or element type");
        }
        ins.dst = static_cast<uint32_t>(val.kind);
        ins.target = addr.byref_elem;
        ins.immediate = d.operand;
    }

    void consume_byref_call(uint32_t slot, const Decoded& d, Instruction& ins, const ByRefFunctionSig& sig) {
        if (pending_ && slot <= pending_->values.back().slot) {
            finish(d.offset);
        }
        for (auto i = ins.b; i > 0; --i) {
            const auto& expected = sig.slots[i];
            const auto actual = take_value(slot + i - 1);
            if (expected.byref) {
                if (actual.kind != Extension::ByRef || actual.byref_elem != expected.element_type) {
                    fail(method_, d.offset, 5, "incompatible byref call argument");
                }
                if (!expected.read_only && actual.byref_readonly) {
                    fail(method_, d.offset, 5, "cannot pass readonly byref to writable parameter");
                }
            } else {
                if (actual.kind == Extension::ByRef) {
                    fail(method_, d.offset, 5, "cannot pass byref to value parameter");
                }
                if (actual.kind != sig.slot_extension(i)) {
                    fail(method_, d.offset, 5, "incompatible wide call argument");
                }
            }
        }
    }

    void consume_byref_return(uint32_t slot, const Decoded& d, const ByRefFunctionSig& sig) {
        if (pending_ && slot <= pending_->values.back().slot) {
            finish(d.offset);
        }
        const auto actual = take_value(slot);
        if (actual.kind == Extension::ByRef) {
            fail(method_, d.offset, 5, "cannot return managed byref");
        }
        if (actual.kind != sig.slot_extension(0)) {
            fail(method_, d.offset, 5, "incompatible return value");
        }
    }

    void consume_static(uint32_t slot, const Decoded& d, Instruction& ins, Extension expected) {
        if (pending_ && slot <= pending_->values.back().slot) {
            finish(d.offset);
        }
        const auto source = take(slot);
        if (expected == Extension::Float64) {
            if (source != Extension::Float64)
                fail(method_, d.offset, 5, "expected R8 for double static field");
            ins.b = static_cast<uint32_t>(Extension::Float64);
        } else if (expected == Extension::Float32) {
            if (source != Extension::Float32)
                fail(method_, d.offset, 5, "expected R4 for float static field");
            ins.b = 0;
        } else if (expected == Extension::PairNative) {
            if (source != Extension::PairNative)
                fail(method_, d.offset, 5, "expected native integer for native static field");
            ins.b = static_cast<uint32_t>(Extension::PairNative);
        } else if (expected == Extension::Pair64) {
            if (source == Extension::None || native_width(source) || floating(source) ||
                source == Extension::ByRef)
                fail(method_, d.offset, 5, "expected I8 for wide static field");
            ins.b = static_cast<uint32_t>(source);
        } else {
            if (source != Extension::None)
                fail(method_, d.offset, 5, "expected I4 for scalar static field");
            ins.b = 0;
        }
    }

    // The common height check has validated every consumed slot. Binary
    // operations must see both types together, before replacing either.
    void consume(uint32_t slot, const Decoded& d, Instruction& ins, WideSignature signature,
                 bool expect_f32 = false, bool next_conv_r4 = false) {
        // Track by the actual pop depth. An intervening call has already
        // bound its signature, so there is no speculative resolver call.
        if (pending_ && slot <= pending_->values.back().slot) {
            if (ins.op == Op::StoreWideLocal || d.effect == Effect::Binary || d.effect == Effect::Compare) {
                pending_->consumer = &ins;
                pending_->left = slot == pending_->values.back().slot;
                pending_ = nullptr;
            } else {
                finish(d.offset);
            }
        }
        if (signature) {
            // Calls transfer whole pairs at the original evaluation depth.
            // Verify even an absent wide proof, and leave lower slots alone.
            if (d.effect == Effect::Call) {
                for (auto i = ins.b; i > 0; --i) {
                    if (take(slot + i - 1) != signature.pair(i))
                        fail(method_, d.offset, 5, "incompatible wide call argument");
                }
            } else if (take(slot) != signature.pair(0)) {
                fail(method_, d.offset, 5,
                     signature.pair(0) == Extension::PairNative ? "expected native integer return value" :
                     floating(signature.pair(0)) ? "expected floating return value" :
                     "expected I8 return value");
            }
            return;
        }
        if (expect_f32) {
            if (take(slot) != Extension::Float32)
                fail(method_, d.offset, 5, "expected R4 for float local");
            return;
        }
        if (ins.op == Op::StoreWideLocal) {
            const auto source = take(slot);
            if (ins.immediate == static_cast<uint32_t>(Extension::Float64)) {
                if (source != Extension::Float64)
                    fail(method_, d.offset, 5, "expected R8 for double local");
            } else if (ins.immediate == static_cast<uint32_t>(Extension::PairNative)) {
                if (source != Extension::PairNative)
                    fail(method_, d.offset, 5, "expected native integer for native local");
            } else if (source == Extension::None || native_width(source) || floating(source) ||
                       source == Extension::ByRef) {
                fail(method_, d.offset, 5, "expected I8 for wide local");
            }
            ins.immediate = static_cast<uint32_t>(source);
            return;
        }
        const bool wide = !current_.empty() && current_.back().slot >= slot;
        if (d.effect == Effect::Unary && (d.op == Op::Convert || d.op == Op::Nop)) {
            const auto source = take(slot);
            if (source == Extension::ByRef) {
                fail(method_, d.offset, 5, "cannot convert managed byref");
            }
            // conv.i4 and conv.u4 keep the low word unchanged for integers,
            // but convert IEEE-754 floats to I32/U32.
            if (d.op == Op::Nop) {
                if (floating(source)) {
                    ins.op = Op::Convert;
                    ins.immediate = wide_operands(source, Extension::None, d.operand);
                }
                return;
            }
            if (d.operand == 0x6b || d.operand == 0x6c || d.operand == 0x76) {
                if (d.operand == 0x76 && floating(source)) {
                    fail(method_, d.offset, 3, "unsigned float conversion requires integer input");
                }
                const auto to = d.operand == 0x6b ? Extension::Float32 : Extension::Float64;
                const auto tag = d.operand == 0x76 && next_conv_r4 ? Extension::Float32 : to;
                ins.immediate = wide_operands(source, tag, d.operand);
                record(slot, to, d.offset);
                return;
            }
            if (floating(source)) {
                if (d.operand >= 0x82 && d.operand <= 0x8b) {
                    fail(method_, d.offset, 3, "unsigned conversion requires integer input");
                }
                const auto to = extension(d.operand);
                ins.immediate = wide_operands(source, Extension::None, d.operand);
                if (to != Extension::None) {
                    record(slot, pair_width(to), d.offset);
                }
                return;
            }
            const auto to = extension(d.operand);
            if (materialize_ && to != Extension::None && (native_pairs_ || !native_width(to))) {
                // Normalize each incoming edge at the producer. A native
                // pair remains distinct from I8 even on a 64-bit host.
                // conv.ovf.u and conv.ovf.u8 check a signed I4 before widening.
                const auto from = source != Extension::None ? source :
                    (d.operand == 0xba || d.operand == 0xd5 ? Extension::Signed64 : to);
                ins.immediate = wide_operands(from, Extension::None, d.operand);
                record(slot, pair_width(to), d.offset);
                return;
            }
            if (paired(source)) {
                ins.immediate = wide_operands(source, Extension::None, d.operand);
            } else {
                ins.immediate |= static_cast<uint32_t>(source) << 8;
            }
            record(slot, converted_width(source, to), d.offset);
            return;
        }
        if (!wide) return;
        const auto value = current_.back();
        if (d.effect == Effect::Binary || d.effect == Effect::Compare) {
            const auto right = take(slot + 1);
            const auto left = take(slot);
            if (left == Extension::ByRef || right == Extension::ByRef) {
                fail(method_, value.origin, 5, "unsupported byref binary operation");
            }
            if (floating(left) || floating(right)) {
                if (!floating(left) || !floating(right)) {
                    fail(method_, value.origin, 5, "incompatible wide operands");
                }
                const bool branch = d.effect == Effect::Compare;
                const bool cmp = d.op >= Op::Ceq && d.op <= Op::CltUn;
                const bool arith = d.op == Op::Add || d.op == Op::Sub || d.op == Op::Mul ||
                                   d.op == Op::Div || d.op == Op::Rem;
                if (!branch && !cmp && !arith) {
                    fail(method_, d.offset, 5, "unsupported floating operation");
                }
                ins.immediate = wide_operands(left, right, 0);
                if (!branch && !cmp) {
                    const auto result_kind = (left == Extension::Float64 || right == Extension::Float64)
                        ? Extension::Float64 : Extension::Float32;
                    record(slot, result_kind, d.offset);
                }
                return;
            }
            const bool shift = shift_operation(d.op);
            // A shift consumes an I4 count. All other supported pairs
            // require identical CLI widths, independent of host pointer size.
            if (left == Extension::None || (shift ? right != Extension::None :
                right == Extension::None || native_width(left) != native_width(right))) {
                fail(method_, value.origin, 5, "incompatible wide operands");
            }
            const bool branch = d.effect == Effect::Compare;
            ins.immediate = wide_operands(left, right, d.op == Op::Checked ? d.operand : 0);
            if (!branch && (d.op < Op::Ceq || d.op > Op::CltUn)) {
                record(slot, pair_width(left), d.offset);
            }
        } else if (d.effect == Effect::Dup) {
            if (paired(value.kind)) {
                ins.immediate = wide_operands(value.kind, Extension::None);
            }
            if (value.kind == Extension::ByRef) {
                push_byref(slot + 1, value.origin, value.byref_elem, value.byref_readonly);
            } else {
                record(slot + 1, value.kind, value.origin);
            }
        } else if (d.effect == Effect::Test) {
            const auto kind = take(slot);
            if (floating(kind) || kind == Extension::ByRef) fail(method_, d.offset, 5, "unsupported floating branch");
            ins.immediate = wide_operands(kind, Extension::None);
        } else if (d.effect == Effect::Pop) {
            current_.pop_back();
        } else if (d.effect == Effect::Unary && floating(value.kind) && d.op == Op::Neg) {
            ins.immediate = wide_operands(take(slot), Extension::None);
            record(slot, value.kind, d.offset);
        } else if (d.effect == Effect::Unary && !floating(value.kind) && value.kind != Extension::ByRef &&
                   (d.op == Op::Not || (d.op == Op::Neg && (native_pairs_ || !native_width(value.kind))))) {
            // Negating an extended I4 can change its high word. Keep the
            // complete I8 result even when the input had no stored pair.
            ins.immediate = wide_operands(take(slot), Extension::None);
            record(slot, pair_width(value.kind), d.offset);
        } else {
            fail(method_, value.origin, 5, "unsupported wide conversion consumer");
        }
    }

private:
    // A bare conv.i8 or conv.u8 from I4 normally carries only a low
    // word. Use the existing wide conversion at the original IL point
    // when it directly feeds an eligible consumer across a block boundary.
    // Both backends reconstruct the same high bits at the original depth.
    bool materialize_input(Instruction* producer) {
        const auto kind = current_.back().kind;
        if (kind == Extension::Pair64) return true;
        if (!producer || producer->op != Op::Convert ||
            !((producer->immediate == 0x6a && kind == Extension::Signed64) ||
              (producer->immediate == 0x6e && kind == Extension::Unsigned64))) return false;
        producer->immediate = wide_operands(kind, Extension::None, producer->immediate);
        high_words_ = std::max(high_words_, current_.back().slot + 1);
        return true;
    }

    struct Value {
        uint32_t slot;
        Extension kind;
        uint32_t origin;
        uint8_t byref_elem = 0;
        bool byref_readonly = false;
        bool operator==(const Value& other) const noexcept {
            return slot == other.slot && kind == other.kind &&
                   byref_elem == other.byref_elem && byref_readonly == other.byref_readonly;
        }
    };

    Value take_value(uint32_t slot) {
        if (current_.empty() || current_.back().slot != slot) return {slot, Extension::None, 0, 0, false};
        const auto value = current_.back();
        current_.pop_back();
        return value;
    }

    Extension take(uint32_t slot) {
        return take_value(slot).kind;
    }

    void record(uint32_t slot, Extension kind, uint32_t origin) {
        if (kind == Extension::None) return;
        if (paired(kind)) high_words_ = std::max(high_words_, slot + 1);
        current_.push_back({slot, kind, origin, 0, false});
    }

    uint32_t high_words_ = 0;

    void spend(uint32_t il) {
        if (current_.size() > budget_) fail(method_, il, 7, "wide stack work limit");
        budget_ -= current_.size();
    }

    const Method& method_;
    size_t& budget_;
    const bool materialize_;
    const bool native_pairs_;
    size_t remaining_slots_ = 256 * 1024;
    bool emitting_ = true;
    std::vector<Value> current_;
    struct Entry {
        std::vector<Value> values;
        bool complete;
        bool mixed = false;
        bool left = false;
        Instruction* consumer = nullptr;  // Code storage is fixed before lowering.
    };
    Entry* pending_ = nullptr;
    std::unordered_map<uint32_t, Entry> entries_;
};

class Decoder {
public:
    Decoder(const Image& image, Function& function, bool fields, bool floating, bool byref = false)
        : image_(image), method_(*function.method), switches_(function.switches),
          fields_(fields), floating_(floating), byref_(byref) {}

    std::vector<Decoded> decode() {
        std::vector<Decoded> result;
        while (cursor_ < method_.il_size) {
            start_ = cursor_;
            result.push_back(next());
        }
        return result;
    }

private:
    uint32_t read(uint32_t width) {
        if (width > method_.il_size - cursor_) {
            fail(method_, start_, 3, "truncated IL operand or opcode");
        }
        uint32_t value = 0;
        for (uint32_t i = 0; i < width; ++i) {
            value |= static_cast<uint32_t>(image_.bytes[method_.il_offset + cursor_++]) << (8 * i);
        }
        return value;
    }

    Decoded variable(bool local, bool store, uint32_t index) const {
        if (index >= (local ? method_.local_count : method_.parameter_count)) {
            fail(method_, start_, 3, local ? "invalid local index" : "invalid argument index");
        }
        const uint32_t slot = index + (local ? method_.parameter_count : 0);
        return {start_, store ? Effect::Store : Effect::Load, Op::Move, slot};
    }

    Decoded variable_addr(bool local, uint32_t index) const {
        if (index >= (local ? method_.local_count : method_.parameter_count)) {
            fail(method_, start_, 3, local ? "invalid local index" : "invalid argument index");
        }
        const uint32_t slot = index + (local ? method_.parameter_count : 0);
        return {start_, Effect::Address, Op::LoadLocalAddr, slot};
    }

    uint32_t relative_target(uint32_t base, int64_t bits, bool short_form) const {
        const int64_t modulus = int64_t{1} << (short_form ? 8 : 32);
        const int64_t target = base + (bits < modulus / 2 ? bits : bits - modulus);
        if (target < 0 || static_cast<size_t>(target) >= method_.il_size) {
            fail(method_, start_, 3, "branch outside method");
        }
        return static_cast<uint32_t>(target);
    }

    Decoded branch(uint32_t opcode) {
        // The short and long branch tables have the same ordering in ECMA-335.
        constexpr Op kinds[] = {Op::Br, Op::BrFalse, Op::BrTrue, Op::Beq, Op::Bge, Op::Bgt,
                                Op::Ble, Op::Blt, Op::BneUn, Op::BgeUn, Op::BgtUn, Op::BleUn, Op::BltUn};
        const bool short_form = opcode < 0x38;
        const uint32_t index = opcode - (short_form ? 0x2b : 0x38);
        const uint32_t bits = read(short_form ? 1 : 4);
        const Effect effect = index == 0 ? Effect::Jump : (index < 3 ? Effect::Test : Effect::Compare);
        return {start_, effect, kinds[index], relative_target(cursor_, bits, short_form)};
    }

    Decoded switch_table() {
        const uint32_t count = read(4);
        if (count > (method_.il_size - cursor_) / 4) {
            fail(method_, start_, 3, "truncated IL switch table");
        }
        // All offsets use the end of the complete table as their origin.
        // The method byte limit and check above bound both addition and storage.
        const uint32_t base = cursor_ + count * 4;
        const uint32_t index = static_cast<uint32_t>(switches_.size());
        auto& targets = switches_.emplace_back();
        targets.reserve(count);
        for (uint32_t i = 0; i < count; ++i) {
            targets.push_back(relative_target(base, read(4), false));
        }
        return {start_, Effect::Switch, Op::Switch, index};
    }

    Decoded next() {
        uint32_t opcode = read(1);
        if (opcode == 0xfe) {
            opcode = 0xfe00u + read(1);
        }
        if (opcode >= 0x02 && opcode <= 0x0d) {
            return variable(opcode >= 6, opcode >= 10, (opcode - 2) % 4);
        }
        if (opcode >= 0x15 && opcode <= 0x1e) {
            return {start_, Effect::Constant, Op::Const, opcode - 0x16u};
        }
        if (opcode >= 0x2b && opcode <= 0x44) {
            return branch(opcode);
        }
        if (opcode >= 0x58 && opcode <= 0x64) {
            constexpr Op binary[] = {Op::Add, Op::Sub, Op::Mul, Op::Div, Op::DivUn, Op::Rem, Op::RemUn,
                                     Op::And, Op::Or, Op::Xor, Op::Shl, Op::Shr, Op::ShrUn};
            return {start_, Effect::Binary, binary[opcode - 0x58]};
        }
        if (opcode >= 0xd6 && opcode <= 0xdb) {
            return {start_, Effect::Binary, Op::Checked, opcode};
        }
        if (extension(opcode) != Extension::None ||
            opcode == 0x67 || opcode == 0x68 || opcode == 0xd1 || opcode == 0xd2 ||
            (opcode >= 0x82 && opcode <= 0x84) || (opcode >= 0x86 && opcode <= 0x88) ||
            (opcode >= 0xb3 && opcode <= 0xb8)) {
            return {start_, Effect::Unary, Op::Convert, opcode};
        }
        if (opcode >= 0xfe01 && opcode <= 0xfe05) {
            constexpr Op tests[] = {Op::Ceq, Op::Cgt, Op::CgtUn, Op::Clt, Op::CltUn};
            return {start_, Effect::Binary, tests[opcode - 0xfe01]};
        }
        if (opcode >= 0x46 && opcode <= 0x4f) {
            if (!byref_) fail(method_, start_, 5, "unsupported IL opcode");
            return {start_, Effect::LoadIndirect, Op::LoadIndirect, opcode};
        }
        if ((opcode >= 0x52 && opcode <= 0x57) || opcode == 0xdf) {
            if (!byref_) fail(method_, start_, 5, "unsupported IL opcode");
            return {start_, Effect::StoreIndirect, Op::StoreIndirect, opcode};
        }
        switch (opcode) {
        case 0x00: return {start_, Effect::None, Op::Nop};
        case 0x0e: return variable(false, false, read(1));
        case 0x0f:
            if (!byref_) fail(method_, start_, 5, "unsupported IL opcode");
            return variable_addr(false, read(1));
        case 0x10: return variable(false, true, read(1));
        case 0x11: return variable(true, false, read(1));
        case 0x12:
            if (!byref_) fail(method_, start_, 5, "unsupported IL opcode");
            return variable_addr(true, read(1));
        case 0x13: return variable(true, true, read(1));
        case 0x1f: {
            uint32_t bits = read(1);
            return {start_, Effect::Constant, Op::Const, bits < 128 ? bits : bits | 0xffffff00u};
        }
        case 0x20: return {start_, Effect::Constant, Op::Const, read(4)};
        case 0x21: return {start_, Effect::Constant, Op::WideConst, read(4), read(4)};
        case 0x22:
            if (!floating_) fail(method_, start_, 5, "unsupported IL opcode");
            return {start_, Effect::Constant, Op::Const, read(4), 0, true};
        case 0x23: {
            if (!floating_) fail(method_, start_, 5, "unsupported IL opcode");
            const uint32_t low = read(4);
            const uint32_t high = read(4);
            return {start_, Effect::Constant, Op::WideConst, low, high, true};
        }
        case 0xfe1c: return {start_, Effect::Constant, Op::NativeSize, read(4)};
        case 0x25: return {start_, Effect::Dup, Op::Move};
        case 0x26: return {start_, Effect::Pop, Op::Nop};
        case 0x28: return {start_, Effect::Call, Op::Call, read(4)};
        case 0x2a: return {start_, Effect::Return, Op::Ret};
        case 0x45: return switch_table();
        case 0x65: return {start_, Effect::Unary, Op::Neg};
        case 0x66: return {start_, Effect::Unary, Op::Not};
        case 0x69: // conv.i4 and conv.u4 preserve all bits for i32 inputs, and convert floats.
        case 0x6d: return {start_, Effect::Unary, Op::Nop, opcode};
        case 0x6b:
        case 0x6c:
        case 0x76:
            if (!floating_) fail(method_, start_, 5, "unsupported IL opcode");
            return {start_, Effect::Unary, Op::Convert, opcode};
        case 0x7f:
            if (!byref_) fail(method_, start_, 5, "unsupported IL opcode");
            return {start_, Effect::Address, Op::LoadStaticAddr, read(4)};
        case 0x7e:
        case 0x80:
            if (!fields_) {
                fail(method_, start_, 5, "unsupported IL opcode");
            }
            return {start_, Effect::Static, opcode == 0x7e ? Op::LoadStatic : Op::StoreStatic, read(4)};
        case 0xfe09: return variable(false, false, read(2));
        case 0xfe0a:
            if (!byref_) fail(method_, start_, 5, "unsupported IL opcode");
            return variable_addr(false, read(2));
        case 0xfe0b: return variable(false, true, read(2));
        case 0xfe0c: return variable(true, false, read(2));
        case 0xfe0d:
            if (!byref_) fail(method_, start_, 5, "unsupported IL opcode");
            return variable_addr(true, read(2));
        case 0xfe0e: return variable(true, true, read(2));
        default:
            if (opcode == 0x24 || opcode == 0x77 || opcode == 0x78 ||
                (opcode >= 0xa6 && opcode < 0xb3) || (opcode >= 0xbb && opcode < 0xc2) ||
                opcode == 0xc4 || opcode == 0xc5 || (opcode >= 0xc7 && opcode < 0xd0) ||
                (opcode > 0xe0 && opcode < 0xfe00) || opcode == 0xfe08 ||
                opcode == 0xfe10 || opcode == 0xfe1b || opcode > 0xfe1e) {
                fail(method_, start_, 3, "invalid IL opcode");
            }
            fail(method_, start_, 5, "unsupported IL opcode");
        }
    }

    const Image& image_;
    const Method& method_;
    std::vector<std::vector<uint32_t>>& switches_;
    bool fields_;
    bool floating_;
    bool byref_;
    uint32_t cursor_ = 0;
    uint32_t start_ = 0;
};

// Convert byte targets to instruction indices before propagating any stack
// state. A target inside an operand is invalid even if both paths are dead.
std::vector<uint32_t> partition(Function& function, std::vector<Decoded>& decoded) {
    const uint32_t count = static_cast<uint32_t>(decoded.size());
    std::vector<uint32_t> block_at(count, unknown);
    block_at[0] = 0;
    for (uint32_t i = 0; i < count; ++i) {
        auto& d = decoded[i];
        const auto resolve = [&](uint32_t& destination) {
            const auto target = std::lower_bound(decoded.begin(), decoded.end(), destination,
                [](const Decoded& item, uint32_t offset) { return item.offset < offset; });
            if (target == decoded.end() || target->offset != destination) {
                fail(*function.method, d.offset, 3, "branch into IL operand");
            }
            destination = static_cast<uint32_t>(target - decoded.begin());
            block_at[destination] = 0;
        };
        if (single_target(d.effect)) {
            resolve(d.operand);
        } else if (d.effect == Effect::Switch) {
            for (auto& destination : function.switches[d.operand]) {
                resolve(destination);
            }
        }
        if (i + 1 < count && (single_target(d.effect) || d.effect == Effect::Switch ||
                             d.effect == Effect::Return)) {
            block_at[i + 1] = 0;
        }
    }
    for (uint32_t i = 0; i < count; ++i) {
        if (block_at[i] != unknown) {
            if (i != 0) {
                function.blocks.back().end = i;
            }
            block_at[i] = static_cast<uint32_t>(function.blocks.size());
            function.blocks.push_back({i, count, unknown});
        }
    }
    return block_at;
}

// Restrict forwarding to adjacent instructions inside one block. Only remove
// a load if the consumer pops its slot. Dup and no-op conversions leave it live.
void forward_copy(Function& function, uint32_t index, Effect effect, uint32_t first_stack) {
    auto& prev = function.code[index - 1];
    auto& current = function.code[index];
    if (prev.op != Op::Move || has_wide_operands(prev) || prev.dst < first_stack || current.op == Op::Nop) {
        return;
    }
    switch (effect) {
    case Effect::Compare:
    case Effect::Binary:
        current.b = prev.a;
        break;
    case Effect::Store:
    case Effect::Unary:
    case Effect::Test:
    case Effect::Switch:
    case Effect::Return:
        current.a = prev.a;
        break;
    default:
        return;
    }
    prev.op = Op::Nop;
}

void reduce_constants(Function& function) {
    // Remember only direct constant writes. A single generation marker per
    // register avoids clearing every slot at every block boundary.
    std::vector<uint32_t> owner(function.register_count, unknown);
    std::vector<uint32_t> values(function.register_count);
    for (const auto& block : function.blocks) {
        for (uint32_t i = block.begin; i < block.end; ++i) {
            auto& ins = function.code[i];
            if (ins.op == Op::Const) {
                if (owner[ins.dst] == block.begin && values[ins.dst] == ins.immediate) {
                    ins.op = Op::Nop;
                } else {
                    values[ins.dst] = ins.immediate;
                    owner[ins.dst] = block.begin;
                }
            } else if ((ins.op == Op::Call && ins.dst != unknown) || ins.op == Op::Intrinsic || ins.op == Op::Checked ||
                       ins.op == Op::Convert || ins.op == Op::LoadStatic ||
                       ins.op == Op::WideConst || ins.op == Op::NativeSize ||
                       ins.op == Op::LoadWideLocal || ins.op == Op::StoreWideLocal ||
                       ins.op == Op::LoadLocalAddr || ins.op == Op::LoadStaticAddr ||
                       ins.op == Op::LoadIndirect ||
                       (ins.op >= Op::Move && ins.op <= Op::CltUn)) {
                // Branches have no destination. A branch-only method can even
                // have an empty register file.
                owner[ins.dst] = unknown;
            }
        }
    }
}

const Method* lookup(const Image& image, uint32_t token) noexcept {
    const uint32_t rid = token & 0xffffffu;
    if ((token >> 24) != 6 || !rid || rid > image.methods.size()) {
        return nullptr;
    }
    const auto& target = image.methods[rid - 1];
    return target.token == token ? &target : nullptr;
}

// Preserve the exact signature tag for binding. conversion() selects the
// storage width and sign or zero extension for each of these I4 stack values.
bool narrow_graph_word(metadata::ElementType type) noexcept {
    using metadata::ElementType;
    return type == ElementType::Boolean || type == ElementType::Char ||
           type == ElementType::I1 || type == ElementType::U1 ||
           type == ElementType::I2 || type == ElementType::U2;
}

bool integer_word(metadata::ElementType type, bool mixed) noexcept {
    using metadata::ElementType;
    return type == ElementType::I4 || (mixed && (type == ElementType::U4 || narrow_graph_word(type)));
}

Extension static_field_extension(uint8_t element_type) noexcept {
    using metadata::ElementType;
    switch (static_cast<ElementType>(element_type)) {
    case ElementType::I8: case ElementType::U8: return Extension::Pair64;
    case ElementType::NativeInt: case ElementType::NativeUInt: return Extension::PairNative;
    case ElementType::R4: return Extension::Float32;
    case ElementType::R8: return Extension::Float64;
    default: return Extension::None;
    }
}

bool supported_byref_primitive(metadata::ElementType type) noexcept {
    using metadata::ElementType;
    switch (type) {
    case ElementType::Boolean: case ElementType::Char:
    case ElementType::I1: case ElementType::U1:
    case ElementType::I2: case ElementType::U2:
    case ElementType::I4: case ElementType::U4:
    case ElementType::I8: case ElementType::U8:
    case ElementType::R4: case ElementType::R8:
    case ElementType::NativeInt: case ElementType::NativeUInt:
        return true;
    default:
        return false;
    }
}

bool parse_byref_signature(const Image& image, const Method& method, ByRefFunctionSig& out) noexcept {
    out.slots.clear();
    const auto n = method.parameter_count;
    if (method.calling_convention || !(method.flags & 0x10u) || (method.impl_flags & 0x20u) ||
        !method.il_size || method.has_sections || n > max_variable_count ||
        method.signature_offset > image.bytes.size() ||
        method.signature_size > image.bytes.size() - method.signature_offset) {
        return false;
    }
    const auto* data = image.bytes.data() + method.signature_offset;
    const size_t size = method.signature_size;
    if (size < 3 || data[0] != 0) return false;
    size_t pos = 1;
    uint32_t count = 0;
    if ((data[pos] & 0x80u) == 0) {
        count = data[pos++];
    } else if ((data[pos] & 0xc0u) == 0x80u) {
        if (pos + 2 > size) return false;
        count = ((static_cast<uint32_t>(data[pos] & 0x3fu) << 8) | data[pos + 1]);
        pos += 2;
        if (count < 128) return false;
    } else if ((data[pos] & 0xe0u) == 0xc0u) {
        if (pos + 4 > size) return false;
        count = ((static_cast<uint32_t>(data[pos] & 0x1fu) << 24) |
                 (static_cast<uint32_t>(data[pos + 1]) << 16) |
                 (static_cast<uint32_t>(data[pos + 2]) << 8) | data[pos + 3]);
        pos += 4;
        if (count < 16384) return false;
    } else {
        return false;
    }
    if (count != n || pos >= size) return false;
    const uint8_t ret = data[pos++];
    if (ret != static_cast<uint8_t>(metadata::ElementType::Void) &&
        !supported_byref_primitive(static_cast<metadata::ElementType>(ret))) {
        return false;
    }
    out.slots.reserve(static_cast<size_t>(n) + 1);
    out.slots.push_back({ret, false, false, false});
    for (uint32_t i = 0; i < n; ++i) {
        if (pos >= size) {
            out.slots.clear();
            return false;
        }
        bool is_byref = false;
        if (data[pos] == static_cast<uint8_t>(metadata::ElementType::ByRef)) {
            is_byref = true;
            ++pos;
            if (pos >= size) {
                out.slots.clear();
                return false;
            }
        }
        const uint8_t elem = data[pos++];
        if (!supported_byref_primitive(static_cast<metadata::ElementType>(elem))) {
            out.slots.clear();
            return false;
        }
        out.slots.push_back({elem, is_byref, false, false});
    }
    if (pos != size) {
        out.slots.clear();
        return false;
    }
    return true;
}

bool byref_signature_returns_pair(const Image& image, const Method& method) noexcept {
    const auto n = method.parameter_count;
    if (method.calling_convention || !(method.flags & 0x10u) || (method.impl_flags & 0x20u) ||
        !method.il_size || method.has_sections || n > max_variable_count ||
        method.signature_offset > image.bytes.size() ||
        method.signature_size > image.bytes.size() - method.signature_offset) {
        return false;
    }
    const auto* data = image.bytes.data() + method.signature_offset;
    const size_t size = method.signature_size;
    const size_t prefix = 1 + (n < 128 ? 1u : n < 16384 ? 2u : 4u);
    if (size <= prefix || data[0] != 0) return false;
    if (!paired(static_field_extension(data[prefix]))) return false;
    ByRefFunctionSig sig;
    return parse_byref_signature(image, method, sig) && sig.wide(0);
}

// The image reader checked the calling convention, canonical compressed
// count and complete signature. A primitive result and each unmodified
// parameter occupy exactly one byte. Binding checks the individual tags.
WideSignature primitive_slots(const Image& image, const Method& method, bool include_scalar = false) noexcept {
    const auto n = method.parameter_count;
    const size_t prefix = 1 + (n < 128 ? 1u : n < 16384 ? 2u : 4u);
    const size_t at = method.signature_offset;
    if ((!include_scalar && (method.supported || method.narrow_scalar)) || method.calling_convention ||
        !(method.flags & 0x10u) || !method.il_size || method.has_sections ||
        n > max_variable_count || method.signature_size != prefix + 1 + n ||
        at > image.bytes.size() || method.signature_size > image.bytes.size() - at ||
        image.bytes[at] != 0) return {};
    const auto* slots = image.bytes.data() + at + prefix;
    if (method.narrow_scalar) {
        // Restrict narrow signatures to the graph's supported word types.
        for (uint32_t i = 0; i <= n; ++i) {
            const auto type = static_cast<metadata::ElementType>(slots[i]);
            if (!integer_word(type, include_scalar)) return {};
        }
    }
    return {slots, n};
}

}  // namespace

Extension WideSignature::pair(uint32_t slot) const noexcept {
    using metadata::ElementType;
    if (!slots || slot > parameter_count) return Extension::None;
    switch (static_cast<ElementType>(slots[slot])) {
    case ElementType::I8: case ElementType::U8: return Extension::Pair64;
    case ElementType::NativeInt: case ElementType::NativeUInt: return Extension::PairNative;
    case ElementType::R4: return Extension::Float32;
    case ElementType::R8: return Extension::Float64;
    default: return Extension::None;
    }
}

bool WideSignature::wide(uint32_t slot) const noexcept {
    return paired(pair(slot));
}

stack::Kind WideSignature::result_kind() const noexcept {
    switch (pair(0)) {
    case Extension::Pair64: return stack::Kind::I64;
    case Extension::PairNative: return stack::Kind::NativeInt;
    case Extension::Float32: case Extension::Float64: return stack::Kind::Float;
    default: return stack::Kind::I32;
    }
}

Extension ByRefFunctionSig::slot_extension(uint32_t slot) const noexcept {
    if (slot >= slots.size()) return Extension::None;
    if (slots[slot].byref) return Extension::ByRef;
    return static_field_extension(slots[slot].element_type);
}

stack::Kind ByRefFunctionSig::result_kind() const noexcept {
    if (slots.empty()) return stack::Kind::I32;
    if (slots[0].element_type == static_cast<uint8_t>(metadata::ElementType::Void)) {
        return stack::Kind::Void;
    }
    switch (slot_extension(0)) {
    case Extension::Pair64: return stack::Kind::I64;
    case Extension::PairNative: return stack::Kind::NativeInt;
    case Extension::Float32: case Extension::Float64: return stack::Kind::Float;
    default: return stack::Kind::I32;
    }
}

WideSignature Function::wide_signature() const noexcept {
    // Generic bodies have their own calling convention. Among all other
    // verified bodies only a wide helper can be neither ABI nor narrow.
    if (!image || !method || initializer_body || bootstrap) return {};
    return primitive_slots(*image, *method);
}

WideSignature Function::integer_signature() const noexcept {
    if (!image || !method || initializer_body || bootstrap || generic_arity || (method->impl_flags & 0x20u))
        return {};
    return primitive_slots(*image, *method, true);
}

ByRefFunctionSig Function::byref_signature() const noexcept {
    if (!image || !method || initializer_body || bootstrap || generic_arity || (method->impl_flags & 0x20u))
        return {};
    ByRefFunctionSig sig;
    if (!parse_byref_signature(*image, *method, sig)) return {};
    return sig;
}

bool Function::byref_returns_pair() const noexcept {
    if (!image || !method || initializer_body || bootstrap || generic_arity || (method->impl_flags & 0x20u))
        return false;
    return byref_signature_returns_pair(*image, *method);
}

class ProgramCompiler {
public:
    ProgramCompiler(const Image& image, Optimization optimization, const Linker* linker = nullptr,
                    const std::vector<const Image*>* dependencies = nullptr,
                    IntegerScope scope = IntegerScope::DirectWide,
                    const StaticLinker* static_linker = nullptr,
                    StaticLayout* static_layout = nullptr,
                    const ByRefLinker* byref_linker = nullptr,
                    ByRefLayout* byref_layout = nullptr)
        : image_(image), optimization_(optimization), linker_(linker), wide_dependencies_(dependencies),
          scope_(scope), static_linker_(static_linker), static_layout_(static_layout),
          byref_linker_(byref_linker), byref_layout_(byref_layout) {}

    Program build(const std::vector<const Method*>& entries, bool generic_leaf = false) {
        if (entries.empty()) {
            throw Error{2, 0, 0, "missing IR entry"};
        }
        if (static_layout_) {
            static_layout_->types.clear();
            static_layout_->fields.clear();
            static_layout_->function_type.clear();
            static_layout_->function_module_type.clear();
        }
        if (byref_layout_) {
            byref_layout_->functions.clear();
        }
        for (const Method* method : entries) {
            if (!method || lookup(image_, method->token) != method) {
                throw Error{2, 0, 0, "entry does not belong to image", linker_ ? &image_ : nullptr};
            }
            if (generic_leaf && (entries.size() != 1 || linker_ || method->calling_convention != 0x10 ||
                                 !(method->flags & 0x10u) || method->local_count))
                fail(*method, 0, 5, "expected static generic leaf");
            enqueue(image_, *method, generic_leaf ? Body::GenericLeaf : Body::Scalar);
        }
        // Discovery may append more methods. Never hold a reference into the
        // growing vector and never recurse on the native stack.
        Program result;
        for (size_t i = 0; i < pending_.size(); ++i) {
            const auto current = pending_[i];
            if (static_layout_) {
                static_layout_->function_type.push_back(unknown);
                static_layout_->function_module_type.push_back(unknown);
            }
            if (byref_layout_) {
                byref_layout_->functions.emplace_back();
            }
            try {
                result.functions.push_back(
                    verify(*current.image, *current.method, current.kind, static_cast<uint32_t>(i)));
            } catch (Error& error) {
                if (linker_ && !error.image) {
                    error.image = current.image;
                }
                throw;
            }
        }
        // Decide linkage before sealing the frame owners. Context hooks and
        // explicit linked builds remain interpreter-only, even for local IL.
        if (wide_dependencies_ && !resolved_member_)
            fail(*entries.front(), 0, 5, "missing wide dependency edge");
        result.linked = requires_linked_frames();
        result.compiled_linked_ = result.linked;
        result.owners_.reserve(pending_.size());
        for (const auto& slot : pending_) result.owners_.push_back({slot.image, slot.method});
        return result;
    }

    std::vector<uint32_t> callbacks(const Program& program, size_t roots, const std::vector<uint32_t>& tokens) {
        const auto& functions = program.functions;
        if (program.linked || !roots || roots > functions.size() || tokens.size() > functions.size() - roots)
            throw Error{5, 0, 0, "invalid local wide callback scope"};
        std::map<uint32_t, bool> requested;
        for (const auto token : tokens) {
            const auto* target = lookup(image_, token);
            if (!target || !target->supported || (target->impl_flags & 0x20u) ||
                !requested.emplace(token, false).second)
                throw Error{5, token, 0, "expected distinct static I4 callbacks"};
        }
        // A multi-root package may contain disconnected subgraphs. Only
        // traverse actual call edges from the supplied roots, once each.
        std::vector<uint32_t> work, selected;
        std::vector<bool> visited(functions.size());
        for (size_t i = 0; i < functions.size(); ++i) {
            const auto& fn = functions[i];
            if (!program.owns_frame(i) || fn.image != &image_ || !is_valid_frame(fn) ||
                fn.initializer != unknown || fn.module_initializer != unknown || fn.generic_arity ||
                fn.frame.returns_void())
                throw Error{5, 0, 0, "invalid local callback frame"};
            if (i >= roots) continue;
            if (!fn.method->supported || requested.count(fn.method->token))
                fail(*fn.method, 0, 5, "expected independent I4 roots");
            visited[i] = true;
            work.push_back(static_cast<uint32_t>(i));
        }
        for (size_t next = 0; next < work.size(); ++next) {
            const auto& from = functions[work[next]];
            for (const auto& ins : from.code) {
                if (ins.op != Op::Call) continue;
                const auto count = from.frame.register_count();
                if (ins.target >= functions.size() || ins.a < from.frame.stack_begin() ||
                    ins.a >= count || ins.b > count - ins.a || ins.dst != ins.a)
                    fail(*from.method, ins.il_offset, 5, "invalid local callback site");
                const auto& to = functions[ins.target];
                if (to.method->token != ins.immediate || to.frame.argument_count != ins.b)
                    fail(*from.method, ins.il_offset, 5, "invalid local callback target");
                if (!visited[ins.target]) {
                    visited[ins.target] = true;
                    work.push_back(ins.target);
                }
                const auto it = requested.find(ins.immediate);
                if (it == requested.end()) continue;
                // Selection applies to a MethodDef, so check every incoming
                // edge to it, including ordinary calls from I4 methods.
                if (!accessible_target(image_, *from.method, ins.il_offset, *to.method, false))
                    fail(*from.method, ins.il_offset, 5, "inaccessible I4 callback");
                if (from.wide_signature() && !it->second) {
                    it->second = true;
                    selected.push_back(ins.target);
                }
            }
        }
        for (const auto& item : requested)
            if (!item.second) throw Error{5, item.first, 0, "missing reachable wide-to-I4 call"};
        return selected;
    }

private:
    enum class Body { Scalar, Wide, ByRef, Initializer, Bootstrap, ClosedI32, GenericLeaf };
    struct Definition {
        const Image* image;
        const Method* method;
        Body kind;
    };

    uint32_t enqueue(const Image& image, const Method& method, Body kind = Body::Scalar) {
        // Every method has already been checked against its owning image's
        // immutable MethodDef vector. Its address identifies that exact row
        // for this compilation only, even if several DLLs use the same RID.
        const auto inserted = indices_.emplace(&method, static_cast<uint32_t>(pending_.size()));
        if (inserted.second) {
            if (linker_ && pending_.size() >= linker_->max_functions) {
                fail(method, 0, 7, "linked function limit");
            }
            pending_.push_back({&image, &method, kind});
        } else if (pending_[inserted.first->second].kind != kind) {
            fail(method, 0, 5, "inconsistent method specialization");
        }
        return inserted.first->second;
    }

    static bool static_void(const Image& image, const Method& method) {
        const auto at = method.signature_offset;
        return (method.flags & 0x10u) && !method.impl_flags && method.parameter_count == 0 &&
               method.signature_size == 3 && at <= image.bytes.size() && image.bytes.size() - at >= 3 &&
               !image.bytes[at] && !image.bytes[at + 1] && image.bytes[at + 2] == 1;
    }

    uint32_t bind_initializer(const Image& image, const Method& method, const Method& init,
                              const std::string& owner) {
        if (lookup(image, init.token) != &init || init.type != owner || init.name != ".cctor" ||
            (init.flags & 0x1800u) != 0x1800u || !static_void(image, init)) {
            fail(method, 0, 5, "invalid linked initializer");
        }
        return enqueue(image, init, Body::Initializer);
    }

    bool requires_linked_frames() const noexcept {
        return linker_ && (!linker_->optional_resolver || resolved_member_ ||
            linker_->initializer || linker_->field || linker_->module_initializer ||
            linker_->generic_i32 || linker_->declaration);
    }

    // An optional resolver can leave the whole graph local. Remember the
    // first single-image operation in case a later MemberRef really links.
    void require_single_image(const Method& method, uint32_t offset, const char* reason) {
        if (!linker_) return;
        if (requires_linked_frames()) fail(method, offset, 5, reason);
        if (!local_only_.status) local_only_ = {5, method.token, offset, reason, &image_};
    }

    bool permits_wide_target(const Image* image) const noexcept {
        const auto& targets = *wide_dependencies_;
        return std::find(targets.begin(), targets.end(), image) != targets.end();
    }

    bool mixed_scope() const noexcept {
        return scope_ == IntegerScope::MixedInteger || scope_ == IntegerScope::FloatGraph ||
               scope_ == IntegerScope::StaticGraph || scope_ == IntegerScope::ByRefGraph;
    }

    bool floating_scope() const noexcept {
        return scope_ == IntegerScope::FloatGraph || scope_ == IntegerScope::StaticGraph ||
               scope_ == IntegerScope::ByRefGraph;
    }

    bool static_scope() const noexcept {
        return scope_ == IntegerScope::StaticGraph || scope_ == IntegerScope::ByRefGraph;
    }

    bool byref_scope() const noexcept {
        return scope_ == IntegerScope::ByRefGraph;
    }

    const ByRefFunctionSig& resolve_byref_sig(const Image& image, const Method& method,
                                              const Method& caller, uint32_t offset) {
        const auto found = byref_sigs_.find(&method);
        if (found != byref_sigs_.end()) return found->second;
        const auto count = method.parameter_count + 1;
        if (count > remaining_assignment_work_) fail(caller, offset, 7, "byref signature work limit");
        remaining_assignment_work_ -= count;
        ByRefFunctionSig sig;
        if (!parse_byref_signature(image, method, sig)) {
            fail(caller, offset, 5, "unsupported byref signature");
        }
        if (const auto status = byref_linker_->resolve_params(byref_linker_->user, image, method, sig.slots)) {
            fail(caller, offset, status, "invalid byref parameter metadata");
        }
        if (sig.slots.size() != count || sig.slots[0].byref || sig.slots[0].read_only || sig.slots[0].out_param) {
            fail(caller, offset, 5, "invalid byref return slot");
        }
        for (size_t i = 1; i < sig.slots.size(); ++i) {
            const auto& slot = sig.slots[i];
            if ((slot.read_only && slot.out_param) ||
                ((slot.read_only || slot.out_param) && !slot.byref)) {
                fail(caller, offset, 5, "invalid byref parameter flags");
            }
        }
        return byref_sigs_.emplace(&method, std::move(sig)).first->second;
    }

    static Body byref_body_kind(const Method& method, const ByRefFunctionSig& sig) noexcept {
        if (sig.has_byref() || sig.returns_void()) return Body::ByRef;
        if (!method.supported && !method.narrow_scalar) return Body::Wide;
        return Body::Scalar;
    }

    uint32_t register_static_type(const Method& caller, uint32_t offset, const Image* owner_image,
                                  uint32_t type_token, uint32_t cctor_fn, uint32_t module_cctor_type,
                                  bool before_field_init, uint32_t word_count) {
        auto& types = static_layout_->types;
        for (uint32_t i = 0; i < types.size(); ++i) {
            const auto& existing = types[i];
            if (existing.image != owner_image || existing.type_token != type_token) continue;
            if (existing.cctor_function != cctor_fn || existing.module_cctor_type != module_cctor_type ||
                existing.before_field_init != before_field_init || existing.word_count != word_count) {
                fail(caller, offset, 5, "inconsistent static type layout");
            }
            return i;
        }
        const auto index = static_cast<uint32_t>(types.size());
        types.push_back({owner_image, type_token, cctor_fn, module_cctor_type, before_field_init, word_count});
        return index;
    }

    uint32_t register_static_field(const Method& caller, uint32_t offset, uint32_t type_index,
                                   uint32_t field_token, uint32_t word_offset, uint8_t element_type,
                                   bool init_only) {
        auto& fields = static_layout_->fields;
        for (uint32_t i = 0; i < fields.size(); ++i) {
            const auto& existing = fields[i];
            if (existing.type_index != type_index || existing.field_token != field_token) continue;
            if (existing.word_offset != word_offset || existing.element_type != element_type ||
                existing.init_only != init_only) {
                fail(caller, offset, 5, "inconsistent static field layout");
            }
            return i;
        }
        const auto index = static_cast<uint32_t>(fields.size());
        fields.push_back({type_index, field_token, word_offset, element_type, init_only});
        return index;
    }

    // Ordinary scalar helpers do not reserve a high-word argument suffix.
    // Check the same signature and visibility for local and foreign edges.
    bool bind_graph_scalar(const Image& image, const Method& caller, const Decoded& d,
                           const Method& method, bool foreign) {
        if (!mixed_scope() || (!method.supported && !method.narrow_scalar)) return false;
        if (method.narrow_scalar) {
            const auto count = method.parameter_count + 1;
            if (count > remaining_assignment_work_) fail(caller, d.offset, 7, "integer signature work limit");
            remaining_assignment_work_ -= count;
            if (!primitive_slots(image, method, true))
                fail(caller, d.offset, 5, "unsupported narrow integer graph signature");
        }
        if ((method.impl_flags & 0x20u) || !accessible_target(image, caller, d.offset, method, foreign))
            fail(caller, d.offset, 5, "inaccessible integer helper");
        return true;
    }

    const Method& bind(const Image& image, const Method& caller, const Decoded& d,
                       WideSignature& signature, const ByRefFunctionSig*& byref_sig) {
        byref_sig = nullptr;
        const Method* target = lookup(image, d.operand);
        if (!target) {
            const uint32_t table = d.operand >> 24;
            if (table == 0x2b && (d.operand & 0xffffffu)) {
                fail(caller, d.offset, 5, "unsupported call reference");
            }
            fail(caller, d.offset, 3, "invalid call token");
        }
        // MethodDef operands always refer to the dependency's own image.
        if (byref_scope()) {
            if (!permits_wide_target(&image) && &image != &image_)
                fail(caller, d.offset, 5, "unsupported byref bridge helper");
            if (!accessible_target(image, caller, d.offset, *target, false))
                fail(caller, d.offset, 5, "inaccessible byref helper");
            byref_sig = &resolve_byref_sig(image, *target, caller, d.offset);
            return *target;
        }
        if (wide_dependencies_) {
            if (!permits_wide_target(&image) && !(static_scope() && &image == &image_))
                fail(caller, d.offset, 5, "unsupported wide bridge helper");
            if (bind_graph_scalar(image, caller, d, *target, false)) return *target;
            if (target->narrow_scalar) fail(caller, d.offset, 5, "unsupported wide bridge helper");
        }
        if (!target->supported) {
            if (!wide_dependencies_) require_single_image(caller, d.offset, "unsupported call signature");
            if (!target->narrow_scalar) {
                signature = primitive_slots(image, *target);
                if (!signature || !wide_target(image, caller, d, *target, signature))
                    fail(caller, d.offset, 5, "unsupported call signature");
            }
        }
        return *target;
    }

    struct BoundCall {
        Op op;
        uint32_t target;
        uint32_t immediate;
        uint32_t arity;
        WideSignature signature{};
        const ByRefFunctionSig* byref_sig = nullptr;
    };

    // Tables validates all row indices. Construct it at most once per image.
    struct MemberBindings {
        explicit MemberBindings(const Image& image) : pe(image.bytes), tables(pe) {}
        metadata::PeView pe;
        metadata::Tables tables;
        metadata::PublicTypeAccess access{tables};
        std::unordered_map<uint64_t, BoundCall> bound;
        std::unordered_map<uint32_t, metadata::ElementType> native_sizes;
        std::vector<bool> generic_owners;
    };

    bool wide_target(const Image& image, const Method& caller, const Decoded& d,
                     const Method& method, WideSignature signature, bool foreign = false) {
        // Charge the argument walk on each edge. A tiny body with a shared
        // large signature must not multiply the verifier work without bound.
        const auto count = method.parameter_count + 1;
        if (count > remaining_assignment_work_) fail(caller, d.offset, 7, "wide signature work limit");
        remaining_assignment_work_ -= count;
        bool wide = false;
        const bool mixed = mixed_scope();
        for (uint32_t i = 0; i < count; ++i) {
            const auto type = static_cast<metadata::ElementType>(signature.slots[i]);
            const auto pair = signature.pair(i);
            if (floating(pair) && !floating_scope()) return false;
            if (pair == Extension::PairNative && !mixed) return false;
            if (paired(pair) || floating(pair)) wide = true;
            else if (!integer_word(type, mixed)) return false;
        }
        if (!wide || (method.impl_flags & 0x20u)) return false;  // No synchronized methods.
        return accessible_target(image, caller, d.offset, method, foreign);
    }

    bool accessible_target(const Image& image, const Method& caller, uint32_t offset,
                           const Method& method, bool foreign) {
        // Static methods on an open owner can have a concrete-looking
        // signature. Check the actual TypeDef rather than its display name.
        auto& module = bindings(image, caller, offset);
        const auto& tables = module.tables;
        if (module.generic_owners.empty()) {
            module.generic_owners.resize(tables.count(2) + 1);
            for (uint32_t i = 1; i <= tables.count(42); ++i) {
                const auto parent = tables.get(42, i, 2);
                if (!(parent & 1u)) module.generic_owners[parent >> 1] = true;
            }
        }
        const auto row = method.token & 0xffffffu;
        uint32_t lo = 1, hi = tables.count(2) + 1;
        while (hi - lo > 1) {
            const auto mid = lo + (hi - lo) / 2;
            if (tables.get(2, mid, 5) <= row) lo = mid;
            else hi = mid;
        }
        if (module.generic_owners[lo]) return false;
        const auto access = method.flags & 7u;
        if (foreign) return access == 6 && module.access.public_class(lo);
        const auto source = caller.token & 0xffffffu;
        const bool same_type = source >= tables.get(2, lo, 5) &&
                               (hi > tables.count(2) || source < tables.get(2, hi, 5));
        if (same_type) return access != 7;
        // For other owners accept only same-assembly access and a visible
        // type. Do not infer private nesting or family access from names.
        return (access == 3 || access == 5 || access == 6) &&
               ((tables.get(2, lo, 0) & 7u) == 0 || module.access.visible(lo));
    }

    MemberBindings& bindings(const Image& image, const Method& caller, uint32_t offset) {
        try {
            return members_.try_emplace(&image, image).first->second;
        } catch (const metadata::ParseError& error) {
            fail(caller, offset, error.status, error.reason);
        }
    }

    metadata::ElementType bind_native_size(const Image& image, const Method& caller, const Decoded& d) {
        // Only a direct framework TypeRef proves a native integer. A local
        // definition or another assembly can use the same namespace and name.
        constexpr std::string_view corelib =
            "System.Private.CoreLib, Version=10.0.0.0, Culture=neutral, PublicKeyToken=7cec85d7bea7798e, Flags=0";
        const auto table = d.operand >> 24;
        const auto rid = d.operand & 0xffffffu;
        if (!rid || (table != 1 && table != 2 && table != 27)) {
            fail(caller, d.offset, 3, "invalid sizeof type token");
        }
        auto& module = bindings(image, caller, d.offset);
        const auto& tables = module.tables;
        if (rid > tables.count(table)) fail(caller, d.offset, 3, "invalid sizeof type row");
        if (table != 1) fail(caller, d.offset, 5, "unsupported sizeof type");
        const auto cached = module.native_sizes.find(rid);
        if (cached != module.native_sizes.end()) return cached->second;
        try {
            const auto scope = tables.get(1, rid, 0);
            const auto name = tables.string(tables.get(1, rid, 1));
            if ((scope & 3u) != 2 || tables.string(tables.get(1, rid, 2)) != "System" ||
                (name != "IntPtr" && name != "UIntPtr")) {
                fail(caller, d.offset, 5, "unsupported sizeof type");
            }
            const auto assembly = metadata::read_assembly_ref(module.pe, tables, scope >> 2);
            if (assembly != runtime_assembly && assembly != corelib) {
                fail(caller, d.offset, 5, "unsupported sizeof assembly");
            }
            const auto type = name == "IntPtr" ? metadata::ElementType::NativeInt :
                                                 metadata::ElementType::NativeUInt;
            return module.native_sizes.emplace(rid, type).first->second;
        } catch (const metadata::ParseError& error) {
            fail(caller, d.offset, error.status, error.reason);
        }
    }

    bool valid_declaration(const MemberDeclaration& result, const Method& caller, const Decoded& d,
                           const metadata::MemberIdentity& member, bool constructed) {
        if (!result.reference_image) return false;
        const auto& reference = bindings(*result.reference_image, caller, d.offset);
        const auto& declaration = bindings(*result.image, caller, d.offset);
        const auto& start = reference.tables;
        const auto& tables = declaration.tables;
        const auto referenced = result.referenced_type & 0xffffffu;
        const auto owner = result.declaring_type & 0xffffffu;
        const auto row = result.method->token & 0xffffffu;
        if (result.referenced_type >> 24 != 2 || result.declaring_type >> 24 != 2 ||
            referenced <= 1 || referenced > start.count(2) || owner <= 1 || owner > tables.count(2) ||
            !reference.access.public_class(referenced) || !declaration.access.public_class(owner) ||
            (result.method->flags & 0x17u) != 0x16u) return false;
        const auto end = owner == tables.count(2) ? tables.count(6) + 1 : tables.get(2, owner + 1, 5);
        if (row < tables.get(2, owner, 5) || row >= end) return false;
        const bool same_module = result.reference_image == result.image;
        if (constructed) return !same_module || referenced != owner;
        if (same_module && referenced == owner) return result.method->type == member.type;
        const auto ns = start.string(start.get(2, referenced, 2));
        const auto name = start.string(start.get(2, referenced, 1));
        if (ns.empty()) return member.type == name;
        return member.type.size() == ns.size() + 1 + name.size() &&
            member.type.compare(0, ns.size(), ns) == 0 && member.type[ns.size()] == '.' &&
            member.type.compare(ns.size() + 1, name.size(), name) == 0;
    }

    BoundCall link(const Image& image, const Method& caller, const Decoded& d,
                   const metadata::MemberIdentity& member, uint32_t caller_arity, bool constructed) {
        MemberDeclaration result;
        const auto link_status = linker_->declaration
            ? linker_->declaration(linker_->user, image, d.operand, caller_arity,
                                   constructed ? nullptr : &member, result)
            : linker_->resolve(linker_->user, image, d.operand, member, result.image, result.method);
        if (link_status) {
            fail(caller, d.offset, link_status, "unresolved linked MemberRef");
        }
        const auto* target = result.image;
        const auto* method = result.method;
        if (wide_dependencies_) {
            const bool source = &image == &image_ || (scope_ != IntegerScope::DirectWide && permits_wide_target(&image));
            if (!source || &image == target || !permits_wide_target(target) || !method)
                fail(caller, d.offset, 5, "wide bridge dependency mismatch");
        }
        if (!target && !method && !constructed && !result.reference_image &&
            !result.referenced_type && !result.declaring_type) {
            BoundCall fallback{Op::Intrinsic, d.operand, 0, 0};
            if (const auto status = resolve_intrinsic(member, fallback.immediate, fallback.arity)) {
                fail(caller, d.offset, status, "unsupported MemberRef call");
            }
            return fallback;
        }
        if (!target || !method || lookup(*target, method->token) != method) {
            fail(caller, d.offset, 4, "linked method does not belong to target image");
        }
        WideSignature signature;
        const ByRefFunctionSig* byref_sig = nullptr;
        if (byref_scope()) {
            if (!accessible_target(*target, caller, d.offset, *method, true))
                fail(caller, d.offset, 5, "inaccessible byref helper");
            byref_sig = &resolve_byref_sig(*target, *method, caller, d.offset);
        } else if (wide_dependencies_) {
            if (!bind_graph_scalar(*target, caller, d, *method, true)) {
                signature = primitive_slots(*target, *method);
                if (!signature || !wide_target(*target, caller, d, *method, signature, true))
                    fail(caller, d.offset, 5, "unsupported wide linked signature");
            }
        } else if (!method->supported || !(method->flags & 0x10u)) {
            fail(caller, d.offset, 5, "unsupported linked call signature");
        }
        // Assembly forwarding belongs to the load context. Only supported
        // scalar signatures may be compared directly across metadata scopes.
        if (!method->signature_size || method->signature_offset > target->bytes.size() ||
            method->signature_size > target->bytes.size() - method->signature_offset) {
            fail(caller, d.offset, 3, "invalid linked signature range");
        }
        const bool owner = linker_->declaration ? valid_declaration(result, caller, d, member, constructed)
                                                : method->type == member.type;
        if (!owner || method->name != member.name ||
            method->signature_size != member.signature.size() ||
            !std::equal(member.signature.begin(), member.signature.end(),
                        target->bytes.data() + method->signature_offset)) {
            fail(caller, d.offset, 4, "linked method identity mismatch");
        }
        if (local_only_.status) throw local_only_;
        resolved_member_ = true;
        const Body body_kind = byref_sig ? byref_body_kind(*method, *byref_sig)
                                         : (signature ? Body::Wide : Body::Scalar);
        return {Op::Call, enqueue(*target, *method, body_kind),
                d.operand, method->parameter_count, signature, byref_sig};
    }

    BoundCall bind_member(const Image& image, const Method& caller, const Decoded& d, uint32_t caller_arity) {
        if (!(d.operand & 0xffffffu)) {
            fail(caller, d.offset, 3, "nil MemberRef call token");
        }
        auto& module = bindings(image, caller, d.offset);
        const uint64_t key = d.operand | (static_cast<uint64_t>(caller_arity) << 32);
        const auto found = module.bound.find(key);
        if (found != module.bound.end()) {
            return found->second;
        }
        metadata::MemberIdentity member;
        bool constructed = false;
        const auto identity_status = linker_
            ? metadata::read_linked_member_identity(module.pe, module.tables, d.operand, member)
            : metadata::read_member_identity(module.pe, module.tables, d.operand, member);
        if (identity_status) {
            const auto rid = d.operand & 0xffffffu;
            if (identity_status != 5 || !linker_ || !linker_->declaration ||
                (module.tables.get(10, rid, 0) & 7u) != 4) {
                fail(caller, d.offset, identity_status, "cannot resolve MemberRef call");
            }
            // A constructed parent has no direct MemberIdentity. Preserve the
            // original name and signature for the independent scalar check.
            constructed = true;
            member.name = module.tables.string(module.tables.get(10, rid, 1));
            const auto sig = module.tables.blob(module.tables.get(10, rid, 2));
            const auto* start = image.bytes.data() + sig.offset;
            member.signature.assign(start, start + sig.size);
        }
        BoundCall result{Op::Intrinsic, d.operand, 0, 0};
        if (linker_) {
            result = link(image, caller, d, member, caller_arity, constructed);
        } else if (const auto status = resolve_intrinsic(member, result.immediate, result.arity)) {
            fail(caller, d.offset, status, "unsupported MemberRef call");
        }
        module.bound.emplace(key, result);
        return result;
    }

    BoundCall bind_generic(const Image& image, const Method& caller, const Decoded& d,
                           uint32_t caller_arity) {
        if (!(d.operand & 0xffffffu)) {
            fail(caller, d.offset, 3, "nil MethodSpec call token");
        }
        auto& cache = bindings(image, caller, d.offset).bound;
        // In an all-Int32 closure only the allowed range of !!n varies.
        const uint64_t key = d.operand | (static_cast<uint64_t>(caller_arity) << 32);
        const auto found = cache.find(key);
        if (found != cache.end()) {
            return found->second;
        }
        const Image* target = nullptr;
        const Method* method = nullptr;
        uint32_t arity = 0;
        if (const auto status = linker_->generic_i32(linker_->user, image, d.operand, caller_arity,
                                                     target, method, arity)) {
            fail(caller, d.offset, status, "unresolved linked MethodSpec");
        }
        if (!target || !method || lookup(*target, method->token) != method) {
            fail(caller, d.offset, 4, "foreign linked MethodSpec target");
        }
        if (method->calling_convention != 0x10 || (method->flags & 0x17u) != 0x16u ||
            method->impl_flags || !method->il_size ||
            method->parameter_count != arity || arity > 8) {
            fail(caller, d.offset, 5, "unsupported linked MethodSpec shape");
        }
        const BoundCall call{Op::Call, enqueue(*target, *method, Body::ClosedI32), d.operand, arity};
        cache.emplace(key, call);
        return call;
    }

    static uint8_t conversion(const Method& method, uint8_t type) {
        using metadata::ElementType;
        switch (static_cast<ElementType>(type)) {
        case ElementType::I1: return 0x67;
        // Boolean storage preserves the low byte, including values other
        // than 0 and 1. A Char is one unsigned UTF-16 code unit.
        case ElementType::Boolean: case ElementType::U1: return 0xd2;
        case ElementType::I2: return 0x68;
        case ElementType::Char: case ElementType::U2: return 0xd1;
        case ElementType::I4: case ElementType::U4: return 0;
        default: fail(method, 0, 5, "unsupported scalar integer type");
        }
    }

    // Slot zero denotes the return type. The image reader whitelists only
    // one-byte integer types on non-generic, static IL methods.
    static uint8_t signature_conversion(const Image& image, const Method& method, uint32_t slot) {
        const auto count = method.parameter_count;
        const auto offset = method.signature_offset;
        const auto size = method.signature_size;
        if (slot > count || size < 3u + count || offset > image.bytes.size() ||
            size > image.bytes.size() - offset) {
            fail(method, 0, 3, "invalid narrow signature range");
        }
        return conversion(method, image.bytes[offset + size - count - 1 + slot]);
    }

    struct Local {
        uint8_t conversion = 0;  // Normalize small integer locals on stloc.
        uint32_t high = unknown;  // Paired local ordinal until the stack peak is known.
        Extension pair = Extension::None;
        uint8_t element_type = static_cast<uint8_t>(metadata::ElementType::I4);
        bool byref = false;
    };

    struct LocalLayout {
        std::vector<Local> slots;
        uint32_t high_words = 0;
    };

    LocalLayout local_layout(const Image& image, const Method& method, Body kind) {
        if (!byref_scope() && (method.locals_i32 || kind == Body::ClosedI32)) return {};
        if (!method.local_count) return {};
        if ((kind != Body::Scalar && kind != Body::Wide && kind != Body::ByRef &&
             !(static_linker_ && (kind == Body::Initializer || kind == Body::Bootstrap))) ||
            method.local_signature >> 24 != 17) {
            fail(method, 0, 5, "unsupported method, sections or locals");
        }
        if (!wide_dependencies_) require_single_image(method, 0, "unsupported method, sections or locals");
        const auto& tables = bindings(image, method, 0).tables;
        try {
            const auto blob = tables.blob(tables.get(17, method.local_signature & 0xffffffu, 0));
            const auto* bytes = image.bytes.data() + blob.offset;
            const auto count = method.local_count;
            if (byref_scope()) {
                const auto nodes = metadata::decode_local_signature_tree(
                    bytes, blob.size, blob.offset, {tables.count(2), tables.count(1), 0, 0});
                if (nodes.size() != count) fail(method, 0, 3, "inconsistent byref locals");
                LocalLayout layout;
                layout.slots.resize(count);
                for (size_t i = 0; i < count; ++i) {
                    const auto& node = nodes[i];
                    if (node.kind == metadata::ElementType::ByRef) {
                        if (node.children.size() != 1 || !node.children[0].children.empty() ||
                            !supported_byref_primitive(node.children[0].kind)) {
                            fail(method, 0, 5, "unsupported byref local type");
                        }
                        layout.slots[i] = Local{0, unknown, Extension::ByRef,
                                                static_cast<uint8_t>(node.children[0].kind), true};
                        continue;
                    }
                    if (!node.children.empty() || !supported_byref_primitive(node.kind)) {
                        fail(method, 0, 5, "unsupported byref local type");
                    }
                    const auto elem = static_cast<uint8_t>(node.kind);
                    if (node.kind == metadata::ElementType::I8 || node.kind == metadata::ElementType::U8) {
                        layout.slots[i] = Local{0, layout.high_words++, Extension::Pair64, elem, false};
                    } else if (node.kind == metadata::ElementType::NativeInt ||
                               node.kind == metadata::ElementType::NativeUInt) {
                        layout.slots[i] = Local{0, layout.high_words++, Extension::PairNative, elem, false};
                    } else if (node.kind == metadata::ElementType::R8) {
                        layout.slots[i] = Local{0, layout.high_words++, Extension::Float64, elem, false};
                    } else if (node.kind == metadata::ElementType::R4) {
                        layout.slots[i] = Local{0, unknown, Extension::Float32, elem, false};
                    } else {
                        layout.slots[i] = Local{conversion(method, elem), unknown, Extension::None, elem, false};
                    }
                }
                return layout;
            }
            // Only unmodified one-byte primitive types are eligible. The
            // signature reader verifies the canonical compressed count.
            const size_t start = 1 + (count < 128 ? 1u : count < 16384 ? 2u : 4u);
            if (blob.size != start + count) {
                // An optional resolver admits only primitive local signatures.
                // Named or compound locals still fail the linked method check.
                fail(method, 0, 5, linker_ ? "unsupported method, sections or locals" : "unsupported scalar locals");
            }
            const auto locals = metadata::decode_local_signature(bytes, blob.size, blob.offset,
                                                                 {tables.count(2), tables.count(1), 0, 0});
            if (locals.count != count || locals.all_i32) fail(method, 0, 3, "inconsistent scalar locals");
            LocalLayout layout;
            layout.slots.resize(count);
            const bool mixed = mixed_scope();
            for (size_t i = 0; i < count; ++i) {
                const auto type = static_cast<metadata::ElementType>(bytes[start + i]);
                if (type == metadata::ElementType::I8 || type == metadata::ElementType::U8) {
                    layout.slots[i] = Local{0, layout.high_words++, Extension::Pair64};
                } else if (mixed &&
                           (type == metadata::ElementType::NativeInt || type == metadata::ElementType::NativeUInt)) {
                    layout.slots[i] = Local{0, layout.high_words++, Extension::PairNative};
                } else if (floating_scope() && type == metadata::ElementType::R8) {
                    layout.slots[i] = Local{0, layout.high_words++, Extension::Float64};
                } else if (floating_scope() && type == metadata::ElementType::R4) {
                    layout.slots[i] = Local{0, unknown, Extension::Float32};
                } else {
                    layout.slots[i].conversion = conversion(method, bytes[start + i]);
                    if (wide_dependencies_ && layout.slots[i].conversion &&
                        !(mixed && narrow_graph_word(type)))
                        fail(method, 0, 5, "unsupported narrow bridge local");
                }
            }
            return layout;
        } catch (const metadata::ParseError& error) {
            fail(method, 0, error.status, error.reason);
        }
    }

    void lower(const Image& image, const Method& method, const Decoded& d, uint32_t& height,
               const Function& function, const LocalLayout& locals, WideStack& wide, Instruction& ins,
               const ByRefFunctionSig* current_sig, std::vector<bool>& local_byref_has_readonly,
               std::vector<bool>& local_byref_loaded_writable, bool next_conv_r4 = false) {
        const uint32_t first_stack = function.frame.stack_begin();
        ins = {d.op, d.offset};
        // A narrow word alongside a paired slot is not marked narrow_scalar
        // by metadata. Project only the declared narrow slots.
        const auto narrow = [&](uint32_t slot) {
            if (current_sig) {
                if (slot >= current_sig->slots.size() || current_sig->slots[slot].byref) return false;
                return narrow_graph_word(static_cast<metadata::ElementType>(current_sig->slots[slot].element_type));
            }
            if (method.narrow_scalar) return true;
            if (!mixed_scope()) return false;
            const auto signature = function.wide_signature();
            return signature && narrow_graph_word(static_cast<metadata::ElementType>(signature.slots[slot]));
        };
        const auto local = [&]() {
            if (d.operand < method.parameter_count) {
                if (current_sig) {
                    const auto& ps = current_sig->slots.at(d.operand + 1);
                    if (ps.byref) return Local{0, unknown, Extension::ByRef, ps.element_type, true};
                    const auto pair = current_sig->slot_extension(d.operand + 1);
                    if (paired(pair)) return Local{0, locals.high_words + d.operand, pair, ps.element_type, false};
                    if (floating(pair)) return Local{0, unknown, pair, ps.element_type, false};
                    const uint8_t conv = narrow_graph_word(static_cast<metadata::ElementType>(ps.element_type))
                        ? conversion(method, ps.element_type) : uint8_t{0};
                    return Local{conv, unknown, Extension::None, ps.element_type, false};
                }
                const auto pair = function.wide_signature().pair(d.operand + 1);
                if (paired(pair)) return Local{0, locals.high_words + d.operand, pair};
                if (floating(pair)) return Local{0, unknown, pair};
                return Local{};
            }
            return locals.slots.empty() ? Local{} : locals.slots[d.operand - method.parameter_count];
        };
        const auto pop = [&](uint32_t count, WideSignature signature = {}, bool expect_f32 = false) {
            if (height < count) {
                fail(method, d.offset, 3, "IL stack underflow");
            }
            height -= count;
            wide.consume(height, d, ins, signature, expect_f32, next_conv_r4);
            return first_stack + height;
        };
        const auto push = [&]() {
            if (height >= method.max_stack) {
                fail(method, d.offset, 3, "IL stack exceeds MaxStack");
            }
            return first_stack + height++;
        };
        switch (d.effect) {
        case Effect::None:
            break;
        case Effect::Load:
            ins.a = d.operand;
            ins.dst = push();
            if (current_sig && d.operand < method.parameter_count && current_sig->slots.at(d.operand + 1).byref) {
                const auto& ps = current_sig->slots[d.operand + 1];
                wide.push_byref(height - 1, d.offset, ps.element_type, ps.read_only);
            } else if (d.operand < method.parameter_count && narrow(d.operand + 1)) {
                ins.immediate = current_sig
                    ? conversion(method, current_sig->slots[d.operand + 1].element_type)
                    : signature_conversion(image, method, d.operand + 1);
                if (ins.immediate) ins.op = Op::Convert;
            } else if (const auto slot = local(); slot.byref) {
                const uint32_t loc_idx = d.operand - method.parameter_count;
                const bool ro = local_byref_has_readonly[loc_idx];
                if (!ro) local_byref_loaded_writable[loc_idx] = true;
                wide.push_byref(height - 1, d.offset, slot.element_type, ro);
            } else if (slot.high != unknown) {
                ins.op = Op::LoadWideLocal;
                ins.b = slot.high;
                wide.push_pair(height - 1, d.offset, slot.pair);
            } else if (slot.pair == Extension::Float32) {
                wide.push_pair(height - 1, d.offset, Extension::Float32);
            }
            break;
        case Effect::Store: {
            ins.dst = d.operand;
            if (current_sig && d.operand < method.parameter_count && current_sig->slots.at(d.operand + 1).byref) {
                fail(method, d.offset, 5, "cannot reassign byref parameter");
            }
            const auto slot = local();
            if (slot.byref) {
                if (height < 1) {
                    fail(method, d.offset, 3, "IL stack underflow");
                }
                --height;
                bool stored_ro = false;
                wide.consume_byref_local_store(height, d, slot.element_type, stored_ro);
                const uint32_t loc_idx = d.operand - method.parameter_count;
                if (stored_ro) {
                    if (local_byref_loaded_writable[loc_idx]) {
                        fail(method, d.offset, 5, "readonly byref stored into writable byref local");
                    }
                    local_byref_has_readonly[loc_idx] = true;
                }
                ins.a = first_stack + height;
                break;
            }
            if (slot.high != unknown) {
                ins.op = Op::StoreWideLocal;
                ins.b = slot.high;
                ins.immediate = static_cast<uint32_t>(slot.pair);
            } else if (slot.conversion) {
                ins.op = Op::Convert;
                ins.immediate = slot.conversion;
            }
            ins.a = pop(1, {}, slot.pair == Extension::Float32);
            break;
        }
        case Effect::Address:
            if (d.op == Op::LoadLocalAddr) {
                const auto slot = local();
                if (slot.byref) {
                    fail(method, d.offset, 5, "cannot take address of byref variable");
                }
                ins.a = d.operand;
                ins.b = slot.high;
                ins.target = slot.element_type;
                ins.immediate = d.operand;
                ins.dst = push();
                wide.push_byref(height - 1, d.offset, slot.element_type, false);
            } else {
                ResolvedStaticField resolved{};
                if (const auto status = static_linker_->resolve_field(
                        static_linker_->user, image, method, d.operand, false, resolved)) {
                    fail(method, d.offset, status, "unsupported linked static field");
                }
                if (!resolved.image || (resolved.type_token >> 24) != 2 || (resolved.field_token >> 24) != 4) {
                    fail(method, d.offset, 5, "invalid linked static field resolution");
                }
                if (resolved.image != &image) {
                    if (!permits_wide_target(resolved.image)) {
                        fail(method, d.offset, 5, "static field outside named dependencies");
                    }
                    resolved_member_ = true;
                }
                uint32_t mod_type_idx = unknown;
                if (resolved.module_cctor) {
                    const uint32_t mod_fn = bind_initializer(*resolved.image, method,
                                                             *resolved.module_cctor, "<Module>");
                    mod_type_idx = register_static_type(method, d.offset, resolved.image,
                                                        0x02000001u, mod_fn, unknown, false, 0);
                }
                uint32_t cctor_fn = unknown;
                if (resolved.type_cctor) {
                    cctor_fn = bind_initializer(*resolved.image, method,
                                                *resolved.type_cctor, resolved.type_cctor->type);
                }
                const uint32_t type_idx = register_static_type(
                    method, d.offset, resolved.image, resolved.type_token, cctor_fn,
                    mod_type_idx, resolved.before_field_init, resolved.type_word_count);
                ins.target = register_static_field(method, d.offset, type_idx, resolved.field_token,
                                                   resolved.word_offset, resolved.element_type,
                                                   resolved.init_only);
                ins.immediate = d.operand;
                const bool in_own_cctor = function.initializer_body &&
                    resolved.image == &image && resolved.type_cctor == &method;
                const bool read_only = resolved.init_only && !in_own_cctor;
                ins.b = read_only ? 1u : 0u;
                ins.dst = push();
                wide.push_byref(height - 1, d.offset, resolved.element_type, read_only);
            }
            break;
        case Effect::LoadIndirect: {
            if (height < 1) {
                fail(method, d.offset, 3, "IL stack underflow");
            }
            const uint32_t addr_slot = height - 1;
            ins.a = first_stack + addr_slot;
            ins.dst = ins.a;
            ins.b = 0;
            wide.consume_load_ind(addr_slot, d, ins);
            break;
        }
        case Effect::StoreIndirect: {
            if (height < 2) {
                fail(method, d.offset, 3, "IL stack underflow");
            }
            height -= 2;
            ins.a = first_stack + height;
            ins.b = first_stack + height + 1;
            wide.consume_store_ind(height, d, ins);
            break;
        }
        case Effect::Constant:
            ins.immediate = d.operand;
            ins.dst = push();
            if (d.op == Op::WideConst) {
                ins.target = d.high;
                wide.push_pair(height - 1, d.offset, d.is_float ? Extension::Float64 : Extension::Pair64);
            } else if (d.is_float) {
                wide.push_pair(height - 1, d.offset, Extension::Float32);
            } else if (d.op == Op::NativeSize) {
                ins.target = static_cast<uint32_t>(bind_native_size(image, method, d));
            }
            break;
        case Effect::Dup:
            ins.a = pop(1);
            push();
            ins.dst = push();
            break;
        case Effect::Pop:
            pop(1);
            break;
        case Effect::Unary:
            ins.immediate = d.op == Op::Nop ? 0u : d.operand;
            ins.a = pop(1);
            ins.dst = push();
            break;
        case Effect::Binary:
            ins.immediate = d.operand;
            ins.a = pop(2);
            ins.b = ins.a + 1;
            ins.dst = push();
            break;
        case Effect::Jump:
            ins.target = d.operand;
            break;
        case Effect::Compare:
            ins.a = pop(2);
            ins.b = ins.a + 1;
            ins.target = d.operand;
            break;
        case Effect::Test:
        case Effect::Switch:
            ins.a = pop(1);
            ins.target = d.operand;
            break;
        case Effect::Call: {
            if (function.initializer_body && method.type == "<Module>") {
                const auto* helper = lookup(image, d.operand);
                if (!helper || (helper->flags & 0x1807u) != 6 || !static_void(image, *helper)) {
                    fail(method, d.offset, 5, "unsupported module initializer helper");
                }
                ins.immediate = d.operand;
                ins.target = enqueue(image, *helper, Body::Bootstrap);
                ins.dst = unknown;
                break;
            }
            const bool generic = (d.operand >> 24) == 0x2b && linker_ && linker_->generic_i32;
            WideSignature signature;
            const ByRefFunctionSig* byref_sig = nullptr;
            if ((d.operand >> 24) == 0x0a || generic) {
                const auto call = generic ? bind_generic(image, method, d, function.generic_arity) :
                                            bind_member(image, method, d, function.generic_arity);
                ins.op = call.op;
                ins.target = call.target;
                ins.immediate = call.immediate;
                ins.b = call.arity;
                signature = call.signature;
                byref_sig = call.byref_sig;
            } else {
                const auto& callee = bind(image, method, d, signature, byref_sig);
                ins.b = callee.parameter_count;
                const Body body_kind = byref_sig ? byref_body_kind(callee, *byref_sig)
                                                 : (signature ? Body::Wide : Body::Scalar);
                ins.target = enqueue(image, callee, body_kind);
                ins.immediate = d.operand;
            }
            if (byref_sig) {
                if (height < ins.b) {
                    fail(method, d.offset, 3, "IL stack underflow");
                }
                height -= ins.b;
                wide.consume_byref_call(height, d, ins, *byref_sig);
                ins.a = first_stack + height;
                if (byref_sig->returns_void()) {
                    ins.dst = unknown;
                } else {
                    ins.dst = push();
                    if (const auto ext = byref_sig->slot_extension(0); ext != Extension::None) {
                        wide.push_pair(height - 1, d.offset, ext);
                    }
                }
            } else {
                ins.a = pop(ins.b, signature);
                ins.dst = push();
                if (const auto pair = signature.pair(0); paired(pair) || floating(pair))
                    wide.push_pair(height - 1, d.offset, pair);
            }
            break;
        }
        case Effect::Static:
            if (static_linker_) {
                ResolvedStaticField resolved{};
                if (const auto status = static_linker_->resolve_field(
                        static_linker_->user, image, method, d.operand, d.op == Op::StoreStatic, resolved)) {
                    fail(method, d.offset, status, "unsupported linked static field");
                }
                if (!resolved.image || (resolved.type_token >> 24) != 2 || (resolved.field_token >> 24) != 4) {
                    fail(method, d.offset, 5, "invalid linked static field resolution");
                }
                if (resolved.image != &image) {
                    if (!permits_wide_target(resolved.image)) {
                        fail(method, d.offset, 5, "static field outside named dependencies");
                    }
                    resolved_member_ = true;
                }
                uint32_t mod_type_idx = unknown;
                if (resolved.module_cctor) {
                    const uint32_t mod_fn = bind_initializer(*resolved.image, method,
                                                             *resolved.module_cctor, "<Module>");
                    mod_type_idx = register_static_type(method, d.offset, resolved.image,
                                                        0x02000001u, mod_fn, unknown, false, 0);
                }
                uint32_t cctor_fn = unknown;
                if (resolved.type_cctor) {
                    cctor_fn = bind_initializer(*resolved.image, method,
                                                *resolved.type_cctor, resolved.type_cctor->type);
                }
                const uint32_t type_idx = register_static_type(
                    method, d.offset, resolved.image, resolved.type_token, cctor_fn,
                    mod_type_idx, resolved.before_field_init, resolved.type_word_count);
                ins.target = register_static_field(method, d.offset, type_idx, resolved.field_token,
                                                   resolved.word_offset, resolved.element_type,
                                                   resolved.init_only);
                ins.immediate = d.operand;
                const auto ext = static_field_extension(resolved.element_type);
                if (d.op == Op::LoadStatic) {
                    ins.dst = push();
                    if (ext != Extension::None) {
                        wide.push_pair(height - 1, d.offset, ext);
                    }
                } else {
                    if (height < 1) {
                        fail(method, d.offset, 3, "IL stack underflow");
                    }
                    --height;
                    wide.consume_static(height, d, ins, ext);
                    ins.a = first_stack + height;
                }
                break;
            }
            if (!function.initializer_body && (d.op == Op::StoreStatic || function.initializer == unknown)) {
                fail(method, d.offset, 5, "static access outside explicit initialization scope");
            }
            if (const auto status = linker_->field(linker_->user, image, method, d.operand, ins.target)) {
                fail(method, d.offset, status, "unsupported linked static field");
            }
            ins.immediate = d.operand;
            if (d.op == Op::LoadStatic) {
                ins.dst = push();
            } else {
                ins.a = pop(1);
            }
            break;
        case Effect::Return:
            if (!function.frame.returns_void()) {
                if (current_sig) {
                    if (height < 1) {
                        fail(method, d.offset, 3, "IL stack underflow");
                    }
                    --height;
                    wide.consume_byref_return(height, d, *current_sig);
                    ins.a = first_stack + height;
                    if (narrow(0)) ins.immediate = conversion(method, current_sig->slots[0].element_type);
                } else {
                    const auto ret_sig = function.returns_pair() ||
                        function.frame.result.kind == stack::Kind::Float
                        ? function.wide_signature() : WideSignature{};
                    ins.a = pop(1, ret_sig);
                    if (narrow(0)) ins.immediate = signature_conversion(image, method, 0);
                }
            }
            if (height != 0) {
                fail(method, d.offset, 3, "nonempty IL stack after ret");
            }
            break;
        }
    }

    Function verify(const Image& image, const Method& method, Body kind, uint32_t fn_index) {
        if (method.has_sections || (kind == Body::Scalar && !method.supported && !method.narrow_scalar)) {
            fail(method, 0, 5, "unsupported method, sections or locals");
        }
        if (kind == Body::Scalar && !method.supported && !mixed_scope()) {
            require_single_image(method, 0, "unsupported method, sections or locals");
        }
        if (!method.il_size || method.il_offset > image.bytes.size() ||
            method.il_size > image.bytes.size() - method.il_offset) {
            fail(method, 0, 3, "invalid IL byte range");
        }
        if (method.il_size > remaining_ || method.parameter_count > max_variable_count ||
            method.local_count > max_variable_count) {
            fail(method, 0, 7, "IR verification limit");
        }
        const auto locals = local_layout(image, method, kind);
        remaining_ -= method.il_size;
        Function function;
        function.method = &method;
        function.image = &image;
        function.initializer_body = kind == Body::Initializer;
        function.bootstrap = kind == Body::Bootstrap;
        auto& frame = function.frame;
        frame.argument_count = method.parameter_count;
        frame.local_count = method.local_count;
        frame.init_locals = method.init_locals;
        frame.uniform.kind = stack::Kind::I32;
        const ByRefFunctionSig* current_sig = nullptr;
        if (byref_scope()) {
            if (function.initializer_body || function.bootstrap) {
                byref_layout_->functions[fn_index].slots = {
                    {static_cast<uint8_t>(metadata::ElementType::Void), false, false, false}};
            } else {
                current_sig = &resolve_byref_sig(image, method, method, 0);
                byref_layout_->functions[fn_index] = *current_sig;
            }
        }
        if (!function.initializer_body && !function.bootstrap) {
            frame.result = frame.uniform;
            if (kind == Body::Wide) frame.result.kind = function.wide_signature().result_kind();
            else if (kind == Body::ByRef && current_sig) frame.result.kind = current_sig->result_kind();
        }
        if (kind == Body::ClosedI32) {
            // The validated generic signature starts with the calling
            // convention and a one-byte compressed count in this subset.
            const size_t at = method.signature_offset;
            if (method.signature_size < 2 || at > image.bytes.size() ||
                method.signature_size > image.bytes.size() - at || image.bytes[at] != 0x10) {
                fail(method, 0, 3, "invalid generic method signature");
            }
            function.generic_arity = image.bytes[at + 1];
            if (!function.generic_arity || function.generic_arity > 8) {
                fail(method, 0, 5, "unsupported linked generic arity");
            }
        }
        if (static_linker_) {
            ResolvedStaticOwner owner{};
            if (const auto status = static_linker_->resolve_owner(static_linker_->user, image, method, owner)) {
                fail(method, 0, status, "invalid static owner");
            }
            uint32_t mod_type_idx = unknown;
            if (owner.module_cctor) {
                const bool is_module_cctor = function.initializer_body && owner.type_token == 0x02000001u;
                const uint32_t mod_fn = is_module_cctor
                    ? fn_index : bind_initializer(image, method, *owner.module_cctor, "<Module>");
                mod_type_idx = register_static_type(method, 0, &image, 0x02000001u, mod_fn, unknown, false, 0);
                if (!function.initializer_body) {
                    function.module_initializer = mod_fn;
                    static_layout_->function_module_type[fn_index] = mod_type_idx;
                }
            }
            if (function.initializer_body) {
                if (owner.type_token == 0x02000001u) {
                    static_layout_->function_type[fn_index] = mod_type_idx;
                } else {
                    static_layout_->function_type[fn_index] = register_static_type(
                        method, 0, &image, owner.type_token, fn_index, mod_type_idx,
                        owner.before_field_init, owner.type_word_count);
                }
            } else if (owner.type_cctor) {
                function.initializer = bind_initializer(image, method, *owner.type_cctor, method.type);
                static_layout_->function_type[fn_index] = register_static_type(
                    method, 0, &image, owner.type_token, function.initializer, mod_type_idx,
                    owner.before_field_init, owner.type_word_count);
            }
        } else {
            if (!function.initializer_body && linker_ && linker_->module_initializer) {
                if (const auto* init = linker_->module_initializer(linker_->user, image)) {
                    function.module_initializer = bind_initializer(image, method, *init, "<Module>");
                }
            }
            if (!function.initializer_body && linker_ && linker_->initializer) {
                if (const auto* init = linker_->initializer(linker_->user, image, method)) {
                    function.initializer = bind_initializer(image, method, *init, method.type);
                }
            }
        }
        auto decoded = Decoder(image, function, (linker_ && linker_->field) || static_linker_ != nullptr,
                               floating_scope(), byref_scope()).decode();
        const uint32_t first_stack = frame.stack_begin();
        const auto block_at = partition(function, decoded);
        // Only potential wide-call participants need full pairs at every
        // I8 producer. Do not bind any call until its block is reachable.
        bool pairs = kind == Body::Wide || kind == Body::ByRef || wide_dependencies_;
        function.code.resize(decoded.size());
        for (size_t i = 0; i < decoded.size(); ++i) {
            function.code[i].il_offset = decoded[i].offset;
            if (!pairs && decoded[i].effect == Effect::Call) {
                const auto* target = lookup(image, decoded[i].operand);
                pairs = target && primitive_slots(image, *target);
            }
        }
        WideStack wide(method, remaining_assignment_work_, pairs, mixed_scope());
        std::vector<bool> local_byref_has_readonly(method.local_count);
        std::vector<bool> local_byref_loaded_writable(method.local_count);

        LocalAssignments assignments(method, function.blocks.size(), remaining_assignment_work_);
        std::vector<uint32_t> work;
        const auto merge = [&](uint32_t index, uint32_t height, Instruction* producer = nullptr) {
            const auto id = block_at[index];
            auto& block = function.blocks[id];
            const bool first = block.entry_height == unknown;
            if (first) {
                block.entry_height = height;
            } else if (block.entry_height != height) {
                fail(method, decoded[index].offset, 3, "inconsistent IL stack at join");
            }
            const auto& target = decoded[index];
            const bool wide_store = height == 1 && target.effect == Effect::Store && locals.high_words &&
                target.operand >= method.parameter_count &&
                locals.slots[target.operand - method.parameter_count].high != unknown;
            const bool binary = height >= 2 && (target.effect == Effect::Compare ||
                (target.effect == Effect::Binary && !shift_operation(target.op)));
            const bool operand = target.effect == Effect::Load || target.effect == Effect::Constant ||
                                 target.effect == Effect::Call;
            wide.merge(id, first, target.offset, height, wide_store || binary || operand, producer);
            if (assignments.merge(id, first, decoded[index].offset)) {
                work.push_back(id);
            }
        };
        merge(0, 0);
        for (size_t next = 0; next < work.size(); ++next) {
            const uint32_t id = work[next];
            const auto& block = function.blocks[id];
            uint32_t height = block.entry_height;
            const bool emit = assignments.begin(id, block, decoded[block.begin].offset, height);
            wide.begin(id, emit);
            for (uint32_t i = block.begin; i < block.end; ++i) {
                assignments.transfer(decoded[i]);
                if (!emit) {
                    continue;
                }
                if (kind == Body::GenericLeaf && decoded[i].effect == Effect::Call)
                    fail(method, decoded[i].offset, 5, "unsupported generic operation");
                const bool next_conv_r4 = i + 1 < block.end &&
                    decoded[i + 1].op == Op::Convert && decoded[i + 1].operand == 0x6b;
                lower(image, method, decoded[i], height, function, locals, wide, function.code[i],
                      current_sig, local_byref_has_readonly, local_byref_loaded_writable, next_conv_r4);
                frame.stack_capacity = std::max(frame.stack_capacity, height);
                if (optimization_ == Optimization::CopyPropagation && i > block.begin) {
                    forward_copy(function, i, decoded[i].effect, first_stack);
                }
            }
            wide.finish(decoded[block.begin].offset);
            assignments.finish(id, height);
            const auto& last = decoded[block.end - 1];
            if (single_target(last.effect)) {
                const bool direct = last.effect == Effect::Jump && block.end - block.begin > 1;
                merge(last.operand, height, direct ? &function.code[block.end - 2] : nullptr);
            } else if (last.effect == Effect::Switch) {
                for (const uint32_t target : function.switches[last.operand]) {
                    merge(target, height);
                }
            }
            if (last.effect != Effect::Jump && last.effect != Effect::Return) {
                if (block.end == decoded.size()) {
                    fail(method, last.offset, 3, "IL falls through method end");
                }
                merge(block.end, height, &function.code[block.end - 1]);
            }
        }
        auto& blocks = function.blocks;
        blocks.erase(std::remove_if(blocks.begin(), blocks.end(),
            [](const Block& block) { return block.entry_height == unknown; }), blocks.end());
        function.verified_stack_capacity_ = frame.stack_capacity;
        const auto argument_words = (kind == Body::Wide || kind == Body::ByRef) ? method.parameter_count : 0u;
        function.verified_high_words_ = wide.high_words() + locals.high_words + argument_words;
        function.register_count = frame.register_count();
        if (locals.high_words || argument_words) {
            // A live local must not alias a paired evaluation slot or the
            // contiguous argument slice passed into another activation.
            const auto base = function.register_count + wide.high_words();
            for (auto& ins : function.code) {
                if (ins.op == Op::LoadWideLocal || ins.op == Op::StoreWideLocal ||
                    (ins.op == Op::LoadLocalAddr && ins.b != unknown)) ins.b += base;
            }
        }
        if (optimization_ == Optimization::RedundantConstants) {
            reduce_constants(function);
        }
        return function;
    }

    const Image& image_;
    Optimization optimization_;
    const Linker* linker_;
    const std::vector<const Image*>* wide_dependencies_;
    IntegerScope scope_;
    const StaticLinker* static_linker_;
    StaticLayout* static_layout_;
    const ByRefLinker* byref_linker_;
    ByRefLayout* byref_layout_;
    bool resolved_member_ = false;
    Error local_only_{};
    size_t remaining_ = max_program_il_bytes;
    size_t remaining_assignment_work_ = max_assignment_work;
    std::vector<Definition> pending_;
    std::unordered_map<const Method*, uint32_t> indices_;
    std::unordered_map<const Method*, ByRefFunctionSig> byref_sigs_;
    std::unordered_map<const Image*, MemberBindings> members_;
};

bool Program::owns_frame(size_t index) const noexcept {
    return linked == compiled_linked_ && functions.size() == owners_.size() && index < owners_.size() &&
           functions[index].image == owners_[index].image && functions[index].method == owners_[index].method;
}

bool is_valid_frame(const Function& function) noexcept {
    const auto& frame = function.frame;
    const auto* method = function.method;
    const auto signature = function.wide_signature();
    ByRefFunctionSig byref_sig;
    const bool is_byref = !signature && !function.initializer_body && !function.bootstrap &&
        method && function.image && !method->supported && !method->narrow_scalar && !function.generic_arity &&
        parse_byref_signature(*function.image, *method, byref_sig) &&
        (byref_sig.has_byref() || byref_sig.returns_void());
    const auto argument_words = (signature || is_byref) ? frame.argument_count : 0u;
    if (!method || !function.image || lookup(*function.image, method->token) != method ||
        frame.stack_capacity != function.verified_stack_capacity_ ||
        !frame.valid() || frame.argument_count != method->parameter_count ||
        function.high_words() < argument_words ||
        function.high_words() - argument_words > frame.stack_capacity + (method->locals_i32 ? 0 : frame.local_count) ||
        frame.local_count != method->local_count || frame.init_locals != method->init_locals ||
        frame.argument_count > max_variable_count || frame.local_count > max_variable_count ||
        frame.stack_capacity > method->max_stack || frame.register_count() != function.register_count ||
        frame.uniform.kind != stack::Kind::I32 || !frame.uniform.initialized) {
        return false;
    }
    if (function.initializer_body || function.bootstrap) {
        return function.initializer_body != function.bootstrap && !frame.argument_count && frame.returns_void();
    }
    if (is_byref) {
        return frame.result.kind == byref_sig.result_kind();
    }
    return frame.result.kind == signature.result_kind();
}

Program compile_linked(const Image& image, const Method& entry, const Linker& linker,
                       Optimization optimization) {
    if (!linker.resolve && !linker.declaration) {
        throw Error{2, entry.token, 0, "missing MemberRef resolver", &image};
    }
    return ProgramCompiler(image, optimization, &linker).build({&entry});
}

Program compile_wide_bridge(const Image& image, const Method& entry, const Image& dependency,
                            const Linker& linker, Optimization optimization) {
    return compile_wide_group(image, entry, {&dependency}, linker, optimization);
}

Program compile_wide_graph(const Image& image, const Method& entry,
                           const std::vector<const Image*>& dependencies, const Linker& linker,
                           Optimization optimization, IntegerScope scope) {
    if (dependencies.empty() || !entry.supported || !linker.resolve || linker.optional_resolver ||
        linker.initializer || linker.module_initializer || linker.field || linker.generic_i32 ||
        linker.declaration || scope == IntegerScope::StaticGraph || scope == IntegerScope::ByRefGraph)
        throw Error{5, entry.token, 0, "invalid wide bridge scope", &image};
    for (auto it = dependencies.begin(); it != dependencies.end(); ++it) {
        if (!*it || *it == &image || std::find(dependencies.begin(), it, *it) != it)
            throw Error{5, entry.token, 0, "invalid wide bridge dependency", &image};
    }
    return ProgramCompiler(image, optimization, &linker, &dependencies, scope).build({&entry});
}

Program compile_static_graph(const Image& image, const Method& entry,
                             const std::vector<const Image*>& dependencies,
                             const Linker& linker, const StaticLinker& static_linker,
                             StaticLayout& layout, Optimization optimization) {
    if (dependencies.empty() || !entry.supported || !linker.resolve || linker.optional_resolver ||
        linker.initializer || linker.module_initializer || linker.field || linker.generic_i32 ||
        linker.declaration || !static_linker.resolve_field || !static_linker.resolve_owner)
        throw Error{5, entry.token, 0, "invalid static graph scope", &image};
    for (auto it = dependencies.begin(); it != dependencies.end(); ++it) {
        if (!*it || *it == &image || std::find(dependencies.begin(), it, *it) != it)
            throw Error{5, entry.token, 0, "invalid static graph dependency", &image};
    }
    return ProgramCompiler(image, optimization, &linker, &dependencies, IntegerScope::StaticGraph,
                           &static_linker, &layout).build({&entry});
}

Program compile_byref_graph(const Image& image, const Method& entry,
                            const std::vector<const Image*>& dependencies,
                            const Linker& linker, const StaticLinker& static_linker,
                            const ByRefLinker& byref_linker, StaticLayout& static_layout,
                            ByRefLayout& byref_layout, Optimization optimization) {
    if (dependencies.empty() || !entry.supported || !linker.resolve || linker.optional_resolver ||
        linker.initializer || linker.module_initializer || linker.field || linker.generic_i32 ||
        linker.declaration || !static_linker.resolve_field || !static_linker.resolve_owner ||
        !byref_linker.resolve_params)
        throw Error{5, entry.token, 0, "invalid byref graph scope", &image};
    for (auto it = dependencies.begin(); it != dependencies.end(); ++it) {
        if (!*it || *it == &image || std::find(dependencies.begin(), it, *it) != it)
            throw Error{5, entry.token, 0, "invalid byref graph dependency", &image};
    }
    return ProgramCompiler(image, optimization, &linker, &dependencies, IntegerScope::ByRefGraph,
                           &static_linker, &static_layout, &byref_linker, &byref_layout).build({&entry});
}

Program compile_wide_group(const Image& image, const Method& entry, const std::vector<const Image*>& dependencies,
                           const Linker& linker, Optimization optimization) {
    return compile_wide_graph(image, entry, dependencies, linker, optimization, IntegerScope::DirectWide);
}

Program compile_wide_chain(const Image& image, const Method& entry, const std::vector<const Image*>& dependencies,
                           const Linker& linker, Optimization optimization) {
    return compile_wide_graph(image, entry, dependencies, linker, optimization, IntegerScope::ChainedWide);
}

Program compile_generic_leaf(const Image& image, const Method& entry) {
    return ProgramCompiler(image, Optimization::None).build({&entry}, true);
}

std::vector<uint32_t> wide_callback_indices(const Image& image, const Program& program,
                                            size_t roots, const std::vector<uint32_t>& tokens) {
    return ProgramCompiler(image, Optimization::None).callbacks(program, roots, tokens);
}

Program compile(const Image& image, const Method& entry, Optimization optimization) {
    return ProgramCompiler(image, optimization).build({&entry});
}

Program compile(const Image& image, const std::vector<const Method*>& entries, Optimization optimization) {
    return ProgramCompiler(image, optimization).build(entries);
}

}  // namespace novaclr::ir
