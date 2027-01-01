#include "write_summary.h"

#include "decode.h"
#include "eh_verify.h"

#include <algorithm>
#include <deque>
#include <map>
#include <tuple>
#include <utility>

namespace novaclr::il {
namespace {

using Index = std::uint32_t;
constexpr Index value = UINT32_MAX;
// A non-escaping borrow derived from an already whole-written argument.
// It can be read or written locally, never returned or stored as a value.
constexpr Index derived = UINT32_MAX - 1;
constexpr std::uint64_t whole = UINT64_MAX;

// Direct arguments use a zero span. A projected byref is always a
// nonempty contiguous range of leaves in its original argument.
struct Origin {
    Index argument;
    Index type;
    Index first;
    Index span;
    std::uint8_t element;
    bool readonly_view = false;

    std::uint64_t map(std::uint64_t bits) const noexcept {
        if (!span) return bits;
        return (bits & (whole >> (64 - span))) << first;
    }
};

// A slot is either an ordinary value or exactly one byref input path. Distinct
// address origins are never merged into a write to both possible targets.
struct State {
    std::vector<Index> slots; // locals, then evaluation stack
    std::vector<Index> bindings; // allocated only for byref starg
    std::vector<std::uint64_t> written;
};

struct Entry {
    State input;
    bool pending = false;
};

bool covers(Code code, std::uint8_t element) {
    switch (code) {
    case Code::StindI1: return element == 2 || element == 4 || element == 5;
    case Code::StindI2: return element == 3 || element == 6 || element == 7;
    case Code::StindI4: return element == 8 || element == 9;
    case Code::StindI8: return element == 10 || element == 11;
    case Code::StindR4: return element == 12;
    case Code::StindR8: return element == 13;
    case Code::StindI: return element == 0x18 || element == 0x19;
    case Code::StindRef:
        return element == 0x0e || element == 0x12 || element == 0x14 || element == 0x1c || element == 0x1d;
    default: return false;
    }
}

// Closed signatures and the ordinary verifier still establish legal
// operand types, permissions and stack discipline. This pass establishes
// only the ordering and coverage of whole input-pointee accesses.
class Solver {
public:
    Solver(const WriteInput& input, Index& remaining) : input_(input), remaining_(remaining) {}

    WriteSummary run() {
        if ((input_.has_eh && input_.regions.empty()) || !input_.il.size || !input_.il.data) return {};
        charge(input_.il.size, 0);
        code_ = decode(input_.il);
        if (code_.empty()) return {};
        charge(2ull * input_.arguments.size() + input_.local_count, 0);
        result_.reach_normal = false;
        result_.returns_value = input_.returns_value;
        result_.may_call = false;
        for (const auto& argument : input_.arguments) {
            result_.arguments.push_back({false, false, false, false, argument.referent});
        }
        targets_.resize(code_.size());
        address_taken_.resize(input_.local_count);
        if (!input_.regions.empty()) prepare_regions();
        for (const auto& ins : code_) {
            if (ins.code == Code::Ldloca) {
                if (ins.operand >= input_.local_count) return {};
                address_taken_[ins.operand] = true;
            }
            if (ins.code == Code::Starg && ins.operand < input_.arguments.size() &&
                input_.arguments[ins.operand].referent && current_.bindings.empty()) {
                charge(input_.arguments.size(), ins.il_offset);
                for (Index i = 0; i < input_.arguments.size(); ++i) current_.bindings.push_back(i);
            }
            if (ins.code == Code::Leave || (ins.code >= Code::Br && ins.code < Code::Switch)) {
                targets_[index(ins.operand)] = true;
            }
            for (auto target : ins.targets) {
                targets_[index(target)] = true;
            }
        }
        current_.written.resize(input_.arguments.size());
        whole_read_.resize(input_.arguments.size());
        current_.slots.resize(input_.local_count, value);
        merge(0);
        while (!queue_.empty()) {
            const auto key = queue_.front();
            queue_.pop_front();
            const auto start = key.first;
            continuation_ = key.second;
            auto& entry = entries_.at(key);
            entry.pending = false;
            charge(cost(entry.input), code_[start].il_offset);
            current_ = entry.input;
            if (!block(start)) return {};
        }
        // Whole-object operations also work for inputs with no layout
        // projection. Do not publish simulated field ordinals for them.
        for (Index i = 0; i < result_.arguments.size(); ++i) {
            auto& effect = result_.arguments[i];
            // Missing whole-value reads may touch padding, never express
            // such a requirement as just the remaining logical fields.
            if (effect.fields.padded && whole_read_[i]) return {};
            const auto mask = effect.fields.mask();
            effect.fields.required &= mask;
            effect.fields.possible &= mask;
            effect.fields.guaranteed &= mask;
            if (!effect.consistent()) return {};
        }
        result_.complete = true;
        return std::move(result_);
    }

private:
    const WriteInput& input_;
    Index& remaining_;
    WriteSummary result_;
    State current_;
    std::vector<bool> whole_read_;
    std::vector<Origin> projections_;
    std::map<std::tuple<Index, Index, Index, Index, std::uint8_t, bool>, Index> projected_;
    std::vector<Decoded> code_;
    std::vector<bool> targets_;
    std::vector<bool> address_taken_;
    // A normal leave through a finally has its own continuation, independent
    // of exceptional cleanup and other leaves entering the same handler.
    using Position = std::pair<Index, Index>; // instruction, continuation
    std::map<Position, Entry> entries_;
    std::deque<Position> queue_;
    Index continuation_ = 0; // 0 has no normal cleanup successor
    std::vector<Position> resumes_;
    std::map<Position, Index> resume_ids_;
    std::multimap<Index, Index> handlers_;
    std::vector<Index> cleanups_;

    void charge(std::uint64_t units, Index offset) {
        if (units > remaining_) {
            throw Failure{Error::LimitExceeded, "Write summary work limit exceeded", unknown_offset, offset};
        }
        remaining_ -= static_cast<Index>(units);
    }

    static std::uint64_t cost(const State& state) {
        return 1ull + state.slots.size() + state.bindings.size() + state.written.size();
    }

    Index index(Index offset) const {
        const auto found = std::lower_bound(code_.begin(), code_.end(), offset,
            [](const Decoded& ins, Index key) { return ins.il_offset < key; });
        if (found == code_.end() || found->il_offset != offset) {
            throw Failure{Error::BadImage, "Invalid summary branch target", unknown_offset, offset};
        }
        return static_cast<Index>(found - code_.begin());
    }

    bool merge(Index destination) { return merge(destination, continuation_); }

    bool merge(Index destination, Index continuation) {
        charge(cost(current_), code_[destination].il_offset);
        const Position key{destination, continuation};
        const auto inserted = entries_.try_emplace(key);
        auto& entry = inserted.first->second;
        bool changed = inserted.second;
        if (changed) {
            entry.input = current_;
        } else {
            if (entry.input.slots != current_.slots || entry.input.bindings != current_.bindings) {
                return false;
            }
            for (Index i = 0; i < current_.written.size(); ++i) {
                const auto common = current_.written[i] & entry.input.written[i];
                if (common != entry.input.written[i]) {
                    entry.input.written[i] = common;
                    changed = true;
                }
            }
        }
        if (changed && !entry.pending) {
            queue_.push_back(key);
            entry.pending = true;
        }
        return true;
    }

    void prepare_regions() {
        charge(code_.size() + 4ull * input_.regions.size(), 0);
        verify_regions(code_, input_.regions);
        for (Index i = 0; i < input_.regions.size(); ++i) {
            const auto& region = input_.regions[i];
            const auto start = index(region.try_offset);
            targets_[start] = true;
            targets_[index(region.handler_offset)] = true;
            if (region.flags == 1) targets_[index(region.type_or_filter)] = true;
            handlers_.emplace(start, i);
            if (region.flags == 2) cleanups_.push_back(i);
        }
        // Wrapped tries are longer than nested ones. Build the continuation
        // from the outside in, so the innermost cleanup executes first.
        std::sort(cleanups_.begin(), cleanups_.end(), [&](Index a, Index b) {
            return input_.regions[a].try_length > input_.regions[b].try_length;
        });
    }

    bool seed_handlers(Index start) {
        // Writes can only accumulate, and storing an input address in a
        // mutable local is unsupported with EH. Thus the protected entry
        // is a conservative lower bound for every exceptional predecessor.
        const auto range = handlers_.equal_range(start);
        for (auto item = range.first; item != range.second; ++item) {
            const auto& region = input_.regions[item->second];
            if (height()) return false;
            if (region.flags < 2) {
                if (!input_.max_stack) return false;
                current_.slots.push_back(value);
                if (region.flags == 1 && !merge(index(region.type_or_filter))) return false;
                if (!merge(index(region.handler_offset))) return false;
                current_.slots.pop_back();
            } else if (!merge(index(region.handler_offset), 0)) {
                return false;
            }
        }
        return true;
    }

    bool leave(const Decoded& ins) {
        charge(cleanups_.size() + std::uint64_t{height()}, ins.il_offset);
        current_.slots.resize(input_.local_count);
        Position next{index(ins.operand), continuation_};
        for (const auto id : cleanups_) {
            const auto& region = input_.regions[id];
            const auto inside = [&](Index offset) {
                return offset >= region.try_offset && offset - region.try_offset < region.try_length;
            };
            if (!inside(ins.il_offset) || inside(ins.operand)) continue;
            charge(1, ins.il_offset);
            const auto saved = resume_ids_.try_emplace(next, static_cast<Index>(resumes_.size() + 1));
            if (saved.second) resumes_.push_back(next);
            next = {index(region.handler_offset), saved.first->second};
        }
        return merge(next.first, next.second);
    }

    bool end_cleanup() {
        if (height()) return false;
        if (!continuation_) return true; // Exceptional exit, no normal resume.
        const auto next = resumes_[continuation_ - 1];
        return merge(next.first, next.second);
    }

    Origin origin(Index slot) const {
        if (slot < input_.arguments.size()) {
            const auto& arg = input_.arguments[slot];
            return {slot, arg.referent, 0, 0, arg.element, false};
        }
        return projections_[slot - input_.arguments.size()];
    }

    bool address(const Origin& base, const WriteField& part, Index site) {
        if (!part.value) return false;
        charge(1, site);
        const auto first = base.first + part.ordinal;
        const auto key = std::make_tuple(base.argument, part.value, first, part.span, part.element,
                                         base.readonly_view);
        const auto size = input_.arguments.size() + projections_.size();
        if (size >= derived) return false;
        const auto slot = projected_.try_emplace(key, static_cast<Index>(size));
        if (slot.second) {
            projections_.push_back({base.argument, part.value, first, part.span, part.element,
                                    base.readonly_view});
        }
        current_.slots.push_back(slot.first->second);
        return true;
    }

    bool push_view(const Origin& base, Index target_type, Index site) {
        if (!target_type) return false;
        charge(1, site);
        const auto key = std::make_tuple(base.argument, target_type, base.first, base.span,
                                         std::uint8_t{0}, true);
        const auto size = input_.arguments.size() + projections_.size();
        if (size >= derived) return false;
        const auto slot = projected_.try_emplace(key, static_cast<Index>(size));
        if (slot.second) {
            projections_.push_back({base.argument, target_type, base.first, base.span, 0, true});
        }
        current_.slots.push_back(slot.first->second);
        return true;
    }

    bool track_fields(const Origin& source, Index count, bool padded) {
        if (!count || count > 64 || (padded && count == 64)) return false;
        if (source.span) {
            return count == source.span && (!padded || result_.arguments[source.argument].fields.padded);
        }
        auto& fields = result_.arguments[source.argument].fields;
        if (fields.count && (fields.count != count || fields.padded != padded)) return false;
        fields.count = count;
        fields.padded = padded;
        return true;
    }

    void read(Index arg, std::uint64_t required = whole) {
        const auto incoming = required & ~current_.written[arg];
        auto& effect = result_.arguments[arg];
        if (incoming && required == whole) whole_read_[arg] = true;
        effect.fields.required |= incoming;
        effect.read_before_write |= incoming != 0;
    }

    void possible_write(Index arg, std::uint64_t bits) {
        auto& effect = result_.arguments[arg];
        effect.may_write = true;
        effect.fields.possible |= bits;
    }

    void write(Index arg, std::uint64_t bits = whole) {
        possible_write(arg, bits);
        auto& written = current_.written[arg];
        written |= bits;
        const auto& fields = result_.arguments[arg].fields;
        if (!fields.padded && written == fields.mask()) written = whole;
    }

    Index height() const {
        return static_cast<Index>(current_.slots.size() - input_.local_count);
    }

    bool consume_values(Index count) {
        auto& slots = current_.slots;
        if (count > height()) return false;
        for (Index i = 0; i < count; ++i) {
            if (slots.back() != value) return false;
            slots.pop_back();
        }
        return true;
    }

    bool call(const Decoded& ins, bool& continues) {
        const bool constructor = ins.code == Code::Newobj;
        if (!constructor && ins.code == Code::Call && ins.prefixes.empty() &&
            input_.resolve_byref_view && height() >= 1) {
            const auto actual = current_.slots.back();
            if (actual != value && actual != derived) {
                const auto source = origin(actual);
                const auto target_type =
                    input_.resolve_byref_view(input_.context, ins.operand, ins.il_offset, source.type);
                if (target_type) {
                    current_.slots.pop_back();
                    if (!push_view(source, target_type, ins.il_offset)) return false;
                    result_.may_call = true;
                    continues = true;
                    return true;
                }
            }
        }
        // Stack effect is enough only if none of the consumed operands
        // depends on a tracked byref, or every tracked operand already has
        // its entire referent physically written and cannot escape.
        const WriteSummary* nested = nullptr;
        PlainCall shape{};
        if (input_.plain_call) {
            shape = input_.plain_call(input_.access, ins.operand, constructor);
            if (shape.valid) {
                if (shape.count > height()) return false;
                charge(shape.count, ins.il_offset);
                auto& slots = current_.slots;
                const auto first = slots.size() - shape.count;
                if (std::all_of(slots.begin() + first, slots.end(), [](Index n) { return n == value; })) {
                    slots.resize(first);
                    if (shape.returns_value) slots.push_back(value);
                    continues = true;
                    result_.may_call = true;
                    return true;
                }
                if (!constructor && shape.non_escaping_args) {
                    bool all_written = true;
                    for (Index i = 0; i < shape.count; ++i) {
                        const auto s = slots[first + i];
                        if (s == value || s == derived) continue;
                        const auto src = origin(s);
                        if (src.readonly_view || current_.written[src.argument] != whole) {
                            all_written = false;
                            break;
                        }
                    }
                    if (all_written) {
                        slots.resize(first);
                        if (shape.returns_value) {
                            slots.push_back(shape.returns_borrow ? derived : value);
                        }
                        continues = true;
                        result_.may_call = true;
                        return true;
                    }
                }
                if (constructor || !ins.prefixes.empty()) return false;
                if (input_.resolve_forward) {
                    WriteSources sources(shape.count);
                    for (Index i = 0; i < shape.count; ++i) {
                        if (slots[first + i] == derived) return false;
                        sources[i] = slots[first + i] != value;
                    }
                    nested = input_.resolve_forward(input_.context, ins.operand, ins.il_offset,
                                                    ins.code == Code::Callvirt, sources);
                    if (!nested || nested->arguments.size() != shape.count ||
                        nested->returns_value != shape.returns_value) return false;
                }
            }
        }
        if (!nested) {
            if (ins.code != Code::Call || !ins.prefixes.empty() || !input_.resolve_call) return false;
            nested = input_.resolve_call(input_.context, ins.operand, ins.il_offset);
        }
        if (!nested || !nested->complete || nested->arguments.size() > height()) return false;
        result_.may_call = true;
        charge(nested->arguments.size(), ins.il_offset);
        auto& slots = current_.slots;
        const auto first = slots.size() - nested->arguments.size();
        // Account for all possible reads before assigning any normal
        // postcondition. A forwarded alias cannot mask an incoming read.
        for (Index i = 0; i < nested->arguments.size(); ++i) {
            const auto actual = slots[first + i];
            const auto& effect = nested->arguments[i];
            if (!effect.consistent()) return false;
            if (!effect.referent) {
                if (actual != value) return false;
                continue;
            }
            if (actual == value || actual == derived || effect.may_escape) return false;
            const auto source = origin(actual);
            if (source.type != effect.referent) return false;
            if (source.readonly_view && (effect.may_write || effect.must_write_normal || effect.fields.possible)) {
                return false;
            }
            const auto& fields = effect.fields;
            if (fields.count && !track_fields(source, fields.count, fields.padded)) return false;
            if (effect.read_before_write) {
                read(source.argument, source.map(fields.count ? fields.required : whole));
            }
            if (effect.may_write) {
                possible_write(source.argument, source.map(fields.count ? fields.possible : whole));
            }
        }
        continues = nested->reach_normal;
        if (!continues) return true;
        for (Index i = 0; i < nested->arguments.size(); ++i) {
            const auto& effect = nested->arguments[i];
            const auto bits = effect.must_write_normal ? whole : effect.fields.guaranteed;
            if (effect.referent && bits) {
                const auto source = origin(slots[first + i]);
                write(source.argument, source.map(bits));
            }
        }
        slots.resize(first);
        if (nested->returns_value) {
            slots.push_back(shape.valid && shape.returns_borrow ? derived : value);
        }
        return true;
    }

    bool indirect(const Decoded& ins) {
        auto& slots = current_.slots;
        const auto op = ins.code;
        const bool load = (op >= Code::LdindI1 && op <= Code::LdindRef) || op == Code::Ldobj;
        if (!load && op != Code::Initobj && !consume_values(1)) return false;
        if (!height()) return false;
        if (slots.back() == value) {
            // An unrelated address never provides a write witness.
            if (!load) slots.pop_back();
            return true;
        }
        if (slots.back() == derived) {
            slots.pop_back();
            if (load) {
                if (op == Code::Ldobj) {
                    if (!input_.resolve_type || !input_.resolve_type(input_.context, ins.operand)) {
                        return false;
                    }
                    slots.push_back(derived);
                } else {
                    slots.push_back(value);
                }
            }
            return true;
        }
        const auto source = origin(slots.back());
        slots.pop_back();
        if (op == Code::Initobj || op == Code::Stobj || op == Code::Ldobj) {
            if (!input_.resolve_type || input_.resolve_type(input_.context, ins.operand) != source.type) {
                return false;
            }
        } else if (!load && !covers(op, source.element)) {
            // Nominal references and enums have no primitive element on
            // their TypeId. Ask the same closed layout used by execution.
            if (source.element || !input_.storage_element ||
                !covers(op, input_.storage_element(input_.access, source.type))) return false;
        }
        if (load) {
            read(source.argument, source.map(whole));
            slots.push_back(value);
        } else {
            if (source.readonly_view) return false;
            write(source.argument, source.map(whole));
        }
        return true;
    }

    bool field(const Decoded& ins) {
        const bool store = ins.code == Code::Stfld;
        if (!input_.field || (store && !consume_values(1)) || !height()) return false;
        auto& slots = current_.slots;
        const auto arg = slots.back();
        slots.pop_back();
        if (arg == derived) {
            const auto part = input_.field(input_.access, ins.operand, 0);
            if (!part.mask()) return false;
            if (ins.code == Code::Ldflda) slots.push_back(derived);
            else if (!store) slots.push_back(part.carries_borrow ? derived : value);
            return true;
        }
        const auto source = arg == value ? Origin{} : origin(arg);
        const auto part = input_.field(input_.access, ins.operand, source.type);
        if (arg != value && !source.readonly_view && current_.written[source.argument] == whole) {
            // Once the entire argument is physically written (e.g. after initobj),
            // subsequent field loads/stores cannot read before write or un-write it,
            // even for explicit layouts or inline-array buffers.
            const auto checked = part.mask() ? part : input_.field(input_.access, ins.operand, 0);
            if (!checked.mask()) return false;
            if (ins.code == Code::Ldflda) slots.push_back(derived);
            else if (!store) slots.push_back(checked.carries_borrow ? derived : value);
            return true;
        }
        if (!part.mask()) return false;
        if (arg != value) {
            if (!track_fields(source, part.count, part.padded)) return false;
            if (ins.code == Code::Ldflda) return address(source, part, ins.il_offset);
            const auto bits = source.map(part.mask());
            if (store) {
                if (source.readonly_view) return false;
                write(source.argument, bits);
            } else {
                read(source.argument, bits);
            }
        }
        // A field address of an independent base has no tracked origin.
        // The callback still requires a closed instance field. The store
        // above cannot put a tracked address into any such field.
        if (!store) slots.push_back(value);
        return true;
    }

    bool transfer(const Decoded& ins) {
        const auto op = ins.code;
        const auto n = ins.operand;
        auto& slots = current_.slots;
        if (op == Code::Nop) return true;
        if (op == Code::Ldfld || op == Code::Stfld || op == Code::Ldflda) return field(ins);
        if ((op >= Code::LdindI1 && op <= Code::StindR8) || op == Code::StindI ||
            op == Code::Initobj || op == Code::Stobj || op == Code::Ldobj) return indirect(ins);
        if (op == Code::Ldloca) {
            if (n >= input_.local_count || slots[n] != value) return false;
            slots.push_back(value);
        } else if (op == Code::Ldarga) {
            if (n >= input_.arguments.size() || input_.arguments[n].referent) return false;
            slots.push_back(value);
        } else if (op == Code::Ldsfld || op == Code::Ldsflda ||
                   op == Code::Ldtoken || op == Code::Sizeof) {
            slots.push_back(value);
        } else if (op == Code::Stsfld) {
            return consume_values(1);
        } else if (op == Code::Localloc || op == Code::Box || op == Code::Unbox ||
                   op == Code::UnboxAny || op == Code::Newarr || op == Code::Ldlen) {
            if (!consume_values(1)) return false;
            slots.push_back(value);
        } else if (op == Code::Ldelema || (op >= Code::LdelemI1 && op <= Code::LdelemRef) ||
                   op == Code::Ldelem) {
            if (!consume_values(2)) return false;
            slots.push_back(value);
        } else if ((op >= Code::StelemI && op <= Code::StelemRef) || op == Code::Stelem) {
            return consume_values(3);
        } else if (op == Code::Ldarg) {
            if (n >= input_.arguments.size()) return false;
            const auto target = current_.bindings.empty() ? n : current_.bindings[n];
            slots.push_back(input_.arguments[n].referent ? target : value);
        } else if (op == Code::Starg) {
            if (n >= input_.arguments.size() || !height()) return false;
            const auto target = input_.arguments[n].referent;
            if (!target) return consume_values(1);
            // Rebinding a formal does not initialize its original target.
            // Handler seeding relies on stable incoming byref origins.
            if (!input_.regions.empty() || slots.back() == value || slots.back() == derived ||
                origin(slots.back()).type != target || origin(slots.back()).readonly_view) {
                return false;
            }
            current_.bindings[n] = slots.back();
            slots.pop_back();
        } else if (op == Code::Ldloc || op == Code::Stloc) {
            if (n >= input_.local_count) return false;
            if (op == Code::Ldloc) {
                slots.push_back(slots[n]);
            } else {
                if (!height()) return false;
                if ((!input_.regions.empty() || address_taken_[n]) && slots.back() != value) return false;
                slots[n] = slots.back();
                slots.pop_back();
            }
        } else if (op == Code::Dup || op == Code::Pop) {
            if (!height()) return false;
            if (op == Code::Dup) slots.push_back(slots.back());
            else slots.pop_back();
        } else if (op == Code::Ldnull || op == Code::Ldstr || op == Code::LdcI4 ||
                   op == Code::LdcI8 || op == Code::LdcR4 || op == Code::LdcR8) {
            slots.push_back(value);
        } else if ((op >= Code::Add && op <= Code::ShrUn) || (op >= Code::Ceq && op <= Code::CltUn) ||
                   (op >= Code::AddOvf && op <= Code::SubOvfUn)) {
            if (!consume_values(2)) return false;
            slots.push_back(value);
        } else if (op == Code::Isinst || op == Code::Castclass ||
                   (op >= Code::Neg && op <= Code::ConvU8) || op == Code::ConvRUn ||
                   (op >= Code::ConvOvfI1Un && op <= Code::ConvOvfUUn) ||
                   (op >= Code::ConvOvfI1 && op <= Code::ConvOvfU8) ||
                   (op >= Code::ConvU2 && op <= Code::ConvOvfU) || op == Code::ConvU) {
            if (!consume_values(1)) return false;
            slots.push_back(value);
        } else {
            return false;
        }
        return true;
    }

    bool block(Index start) {
        if (!handlers_.empty() && !seed_handlers(start)) return false;
        for (auto pc = start; pc < code_.size(); ++pc) {
            if (pc != start && targets_[pc]) return merge(pc);
            const auto& ins = code_[pc];
            charge(1, ins.il_offset);
            if (!ins.prefixes.empty() &&
                (ins.prefixes.size() != 1 || ins.prefixes[0].code != Code::Constrained ||
                 (ins.code != Code::Call && ins.code != Code::Callvirt))) return false;
            const auto op = ins.code;
            if (op == Code::Ret) {
                if (!consume_values(input_.returns_value ? 1u : 0u) || height()) return false;
                charge(current_.written.size(), ins.il_offset);
                for (Index i = 0; i < current_.written.size(); ++i) {
                    auto& effect = result_.arguments[i];
                    auto& guaranteed = effect.fields.guaranteed;
                    if (result_.reach_normal) guaranteed &= current_.written[i];
                    else guaranteed = current_.written[i];
                    effect.must_write_normal = guaranteed == whole;
                }
                result_.reach_normal = true;
                return true;
            }
            if (op == Code::Throw) return consume_values(1);
            if (op == Code::Rethrow) return !input_.regions.empty() && !height();
            if (op == Code::Endfilter) return !input_.regions.empty() && consume_values(1) && !height();
            if (op == Code::Leave) return leave(ins);
            if (op == Code::Endfinally) return !input_.regions.empty() && end_cleanup();
            if (op == Code::Br) return merge(index(ins.operand));
            if (op == Code::Switch) {
                if (!consume_values(1)) return false;
                for (const auto target : ins.targets) {
                    if (!merge(index(target))) return false;
                }
            } else if (op >= Code::Brfalse && op <= Code::BltUn) {
                const auto count = op == Code::Brfalse || op == Code::Brtrue ? 1u : 2u;
                if (!consume_values(count) || !merge(index(ins.operand))) return false;
            } else if (op == Code::Call || op == Code::Callvirt || op == Code::Newobj) {
                bool continues = false;
                if (!call(ins, continues) || height() > input_.max_stack) return false;
                if (!continues) return true;
            } else if (!transfer(ins) || height() > input_.max_stack) {
                return false;
            }
        }
        return false;
    }
};

}  // namespace

WriteSummary summarize_writes(const WriteInput& input, std::uint32_t& remaining) {
    return Solver(input, remaining).run();
}

}  // namespace novaclr::il
