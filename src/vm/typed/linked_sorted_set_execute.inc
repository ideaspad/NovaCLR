#include "vm/typed/linked_sorted_set.h"
#include "vm/typed/linked_resource.h"

#include <algorithm>
#include <cstdint>
#include <deque>
#include <functional>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace novaclr::vm::typed {
namespace sorted_set_exec {

using B = LinkedSortedSet::Body;
using F = LinkedSortedSet::FieldSlot;
using T = LinkedSortedSet::TypeSlot;

enum class SKind : uint8_t {
    Void, I32, I64, BoxedI32, Item, Ref, String, Comparer, TypeHandle, ResMgr,
    Enumerator, ElemCount, BitHelper, SpanInt, RoSpanInt, RoSpanByte,
    NodePair, Delegate, Display, ListTmp, QueueTmp, ArrayTmp, IntBufArray,
    ListEnum, ExtIntArray, ExtStrArray, ExtContainer, ExtSeq, ExtIter, ByRef, Exception
};

enum class RefTarget : uint8_t {
    FrameLocal = 0,
    FrameArg,
    RevEnumField,
    BoxedEnumRef,
    StackArrayField,
    SpanIntElem,
    RoSpanByteElem,
    ScratchSlot,
};

struct SVal {
    SKind kind = SKind::Void;
    uint8_t sub = 0;
    uint16_t aux = 0;
    uint32_t a = 0;
    uint32_t b = 0;
    uint32_t c = 0;
    uint32_t d = 0;
    uint32_t e = 0;
    uint64_t wide = 0;

    static SVal i32(uint32_t v) noexcept { SVal s; s.kind = SKind::I32; s.a = v; return s; }
    static SVal i32s(int32_t v) noexcept { return i32(static_cast<uint32_t>(v)); }
    static SVal i64(uint64_t v) noexcept { SVal s; s.kind = SKind::I64; s.wide = v; return s; }
    static SVal boxed_i32(uint32_t v) noexcept { SVal s; s.kind = SKind::BoxedI32; s.a = v; return s; }
    static SVal item(uint32_t v) noexcept { SVal s; s.kind = SKind::Item; s.a = v; return s; }
    static SVal gc_ref(uint32_t id) noexcept { SVal s; s.kind = SKind::Ref; s.a = id; return s; }
    static SVal null_ref() noexcept { return gc_ref(0u); }
    static SVal str(uint32_t id) noexcept { SVal s; s.kind = SKind::String; s.a = id; return s; }
    static SVal cmp(uint32_t id) noexcept { SVal s; s.kind = SKind::Comparer; s.a = id; return s; }
    static SVal ext_int_arr(uint32_t id) noexcept { SVal s; s.kind = SKind::ExtIntArray; s.a = id; return s; }
    static SVal ext_str_arr(uint32_t id) noexcept { SVal s; s.kind = SKind::ExtStrArray; s.a = id; return s; }
    static SVal ext_container(Kind k, uint32_t id) noexcept {
        SVal s; s.kind = SKind::ExtContainer; s.sub = static_cast<uint8_t>(k); s.a = id; return s;
    }
    static SVal ext_seq(uint32_t idx) noexcept { SVal s; s.kind = SKind::ExtSeq; s.a = idx; return s; }

    bool truthy() const noexcept {
        switch (kind) {
        case SKind::Void: return false;
        case SKind::I64: return wide != 0;
        case SKind::BoxedI32: return true;
        default: return a != 0;
        }
    }

    uint32_t u32() const noexcept {
        if (kind == SKind::I64) return static_cast<uint32_t>(wide);
        return a;
    }

    int32_t s32() const noexcept { return interp::signed_bits(u32()); }

    uint64_t u64() const noexcept {
        if (kind == SKind::I64) return wide;
        return static_cast<uint64_t>(a);
    }

    int64_t s64() const noexcept {
        if (kind == SKind::I64) return static_cast<int64_t>(wide);
        return static_cast<int64_t>(interp::signed_bits(a));
    }
};

struct ExcData {
    const char* reason = "System.Exception";
    uint32_t msg_str = 0;
    uint32_t param_str = 0;
    bool has_actual = false;
    uint32_t actual_i32 = 0;
    unsigned arity = 0;
};

struct RaisedExc {
    ExcData data;
    const metadata::Image* image = nullptr;
    uint32_t method_token = 0;
    uint32_t il_offset = 0;
};

struct DisplayObj {
    uint32_t a = 0; // index or toRemove list_id
    uint32_t b = 0; // count
    SVal arr{};     // CopyTo array
};

struct ExtIterState {
    uint8_t mode = 0; // 0=int_arr, 1=str_arr, 2=vector_copy, 3=boxed_sorted_enum
    uint32_t ref_id = 0;
    int32_t idx = -1;
    std::vector<uint32_t> snapshot;
};

struct ActiveFinally {
    uint32_t handler_idx = 0;
    bool unwinding = false;
    uint32_t leave_target = 0;
};

struct SFrame {
    uint16_t body_id = 0;
    std::vector<SVal> args;
    std::vector<SVal> locals;
    std::vector<SVal> stack;
    std::vector<ActiveFinally> pending_finally;
    bool has_pending_exc = false;
    RaisedExc pending_exc;
};

inline uint16_t dispatch_virtual_set(const Storage& storage, uint32_t recv_ref, uint16_t bid) {
    if (!recv_ref || !is_sorted_subset_gc_tag(storage.type(recv_ref))) return bid;
    switch (bid) {
    case B::SetAddIfNotPresent: return B::SubAddIfNotPresent;
    case B::SetContains: return B::SubContains;
    case B::SetDoRemove: return B::SubDoRemove;
    case B::SetClear: return B::SubClear;
    case B::SetIsWithinRange: return B::SubIsWithinRange;
    case B::SetGetMinInternal: return B::SubGetMinInternal;
    case B::SetGetMaxInternal: return B::SubGetMaxInternal;
    case B::SetInOrderTreeWalk: return B::SubInOrderTreeWalk;
    case B::SetBreadthFirstTreeWalk: return B::SubBreadthFirstTreeWalk;
    case B::SetFindNode: return B::SubFindNode;
    case B::SetInternalIndexOf: return B::SubInternalIndexOf;
    case B::SetVersionCheck: return B::SubVersionCheck;
    case B::SetTotalCount: return B::SubTotalCount;
    case B::SetGetViewBetween: return B::SubGetViewBetween;
    default: return bid;
    }
}

struct SortedSetRunner {
    const LinkedSortedSet::Graph& g;
    Storage& storage;
    StringPool& strings;
    IntLists& int_lists;
    uint64_t& remaining;
    uint32_t max_depth;
    std::function<void(const metadata::Image&, uint32_t, uint32_t, uint32_t,
                       const metadata::Image&, uint32_t, const char*, const char*, const char*)> audit;

    std::deque<SFrame> frames;
    std::vector<SVal> scratch;
    std::vector<ExcData> exceptions;
    std::vector<DisplayObj> displays;
    std::vector<std::vector<uint32_t>> lists;
    std::vector<std::deque<uint32_t>> queues;
    std::vector<std::vector<uint32_t>> item_arrays;
    std::vector<std::vector<int32_t>> int_buffers;
    std::vector<std::vector<uint32_t>> ext_seqs;
    std::vector<ExtIterState> ext_iters;
    bool thrown = false;
    RaisedExc final_exc;

    void charge(uint64_t n = 1) {
        if (remaining < n) throw StorageError{7, "SortedSet execution budget exhausted"};
        remaining -= n;
    }

    void emit(const metadata::Image& src_img, uint32_t caller_tok, uint32_t il, uint32_t opnd,
              const metadata::Image& dst_img, const Method& callee, const char* stage) {
        if (audit) {
            audit(src_img, caller_tok, il, opnd, dst_img, callee.token,
                  callee.type.c_str(), callee.name.c_str(), stage);
        }
    }

    void emit_throw(const LinkedSortedSet::CompiledBody& cur, uint32_t il) {
        if (audit) {
            audit(*cur.image, cur.fn.method->token, il, 0u, *cur.image, cur.fn.method->token,
                  cur.fn.method->type.c_str(), cur.fn.method->name.c_str(), "throw");
        }
    }

    int32_t compare_strings(uint32_t left, uint32_t right) {
        if (left == right) return 0;
        if (!left) return -1;
        if (!right) return 1;
        return interp::signed_bits(strings.culture(StringOp::CompareTo, left, {right}));
    }

    std::u16string val_to_u16(const SVal& v) {
        if (v.kind == SKind::String) return v.a ? strings.text(v.a) : std::u16string{};
        if (v.kind == SKind::BoxedI32 || v.kind == SKind::I32) {
            const int32_t n = v.s32();
            const std::string s = std::to_string(n);
            return std::u16string(s.begin(), s.end());
        }
        return {};
    }

    uint32_t format_3(uint32_t fmt_id, const SVal& a0, const SVal& a1) {
        const std::u16string& fmt = fmt_id ? strings.text(fmt_id) : std::u16string{};
        const std::u16string s0 = val_to_u16(a0);
        const std::u16string s1 = val_to_u16(a1);
        std::u16string out;
        out.reserve(fmt.size() + s0.size() + s1.size());
        for (size_t i = 0; i < fmt.size(); ++i) {
            if (fmt[i] == u'{') {
                if (i + 1 < fmt.size() && fmt[i + 1] == u'{') { out.push_back(u'{'); ++i; continue; }
                if (i + 2 < fmt.size() && fmt[i + 2] == u'}') {
                    if (fmt[i + 1] == u'0') { out += s0; i += 2; continue; }
                    if (fmt[i + 1] == u'1') { out += s1; i += 2; continue; }
                }
            } else if (fmt[i] == u'}' && i + 1 < fmt.size() && fmt[i + 1] == u'}') {
                out.push_back(u'}'); ++i; continue;
            }
            out.push_back(fmt[i]);
        }
        return strings.create(out);
    }

    SVal& resolve_slot(const SVal& addr) {
        if (addr.kind != SKind::ByRef) throw StorageError{3, "expected SortedSet ByRef"};
        const auto rt = static_cast<RefTarget>(addr.sub);
        if (rt == RefTarget::FrameLocal) return frames.at(addr.aux).locals.at(addr.a);
        if (rt == RefTarget::FrameArg) return frames.at(addr.aux).args.at(addr.a);
        if (rt == RefTarget::ScratchSlot) return scratch.at(addr.a);
        throw StorageError{3, "non-slot ByRef dereference"};
    }

    std::vector<uint32_t> snapshot_ext_container(Kind k, uint32_t id) {
        std::vector<uint32_t> out;
        if (k == Kind::IntList) {
            const auto count = static_cast<size_t>(int_lists.length(id));
            const auto& v = int_lists.items(id);
            out.reserve(count);
            for (size_t i = 0; i < count; ++i) out.push_back(static_cast<uint32_t>(v[i]));
        } else if (k == Kind::TextList) {
            const auto count = static_cast<size_t>(int_lists.length(id));
            const auto& data = int_lists.items(id, 14u);
            const auto words = closed_list_words(14u);
            out.reserve(count);
            for (size_t i = 0; i < count; ++i) {
                uint64_t cell = 0;
                if (words == 2u) std::memcpy(&cell, data.data() + i * words, sizeof(cell));
                else cell = static_cast<uint32_t>(data[i]);
                out.push_back(static_cast<uint32_t>(cell));
            }
        } else {
            const int32_t len = int_lists.linear_length(id);
            out.reserve(static_cast<size_t>(len));
            for (int32_t i = 0; i < len; ++i) {
                out.push_back(static_cast<uint32_t>(int_lists.linear_item(k, id, i)));
            }
        }
        return out;
    }

    SVal read_field(const SVal& obj, F f, const LinkedSortedSet::CompiledBody& cur, uint32_t il) {
        auto check_obj = [&](uint32_t ref) {
            if (!ref) {
                emit_throw(cur, il);
                throw RaisedExc{{"System.NullReferenceException"}, cur.image, cur.fn.method->token, il};
            }
        };
        switch (f) {
        case F::SetRoot: check_obj(obj.a); return SVal::gc_ref(SortedSetStorage::read_ref(storage, obj.a, SortedSetStorage::kSetRoot));
        case F::SetCount: check_obj(obj.a); return SVal::i32(SortedSetStorage::read_u32(storage, obj.a, SortedSetStorage::kSetCount));
        case F::SetVersion: check_obj(obj.a); return SVal::i32(SortedSetStorage::read_u32(storage, obj.a, SortedSetStorage::kSetVersion));
        case F::SetComparer: check_obj(obj.a); return SVal::cmp(SortedSetStorage::read_u32(storage, obj.a, SortedSetStorage::kSetComparer));
        case F::SubUnderlying: check_obj(obj.a); return SVal::gc_ref(SortedSetStorage::read_ref(storage, obj.a, SortedSetStorage::kSubUnderlying));
        case F::SubMin: check_obj(obj.a); return SVal::item(SortedSetStorage::read_u32(storage, obj.a, SortedSetStorage::kSubMin));
        case F::SubMax: check_obj(obj.a); return SVal::item(SortedSetStorage::read_u32(storage, obj.a, SortedSetStorage::kSubMax));
        case F::SubCountVersion: check_obj(obj.a); return SVal::i32(SortedSetStorage::read_u32(storage, obj.a, SortedSetStorage::kSubCountVer));
        case F::SubLBoundActive: check_obj(obj.a); return SVal::i32(SortedSetStorage::read_u32(storage, obj.a, SortedSetStorage::kSubFlags) & 1u);
        case F::SubUBoundActive: check_obj(obj.a); return SVal::i32((SortedSetStorage::read_u32(storage, obj.a, SortedSetStorage::kSubFlags) >> 1u) & 1u);
        case F::NodeItem: check_obj(obj.a); return SVal::item(SortedSetStorage::read_u32(storage, obj.a, SortedSetStorage::kNodeItem));
        case F::NodeLeft: check_obj(obj.a); return SVal::gc_ref(SortedSetStorage::read_ref(storage, obj.a, SortedSetStorage::kNodeLeft));
        case F::NodeRight: check_obj(obj.a); return SVal::gc_ref(SortedSetStorage::read_ref(storage, obj.a, SortedSetStorage::kNodeRight));
        case F::NodeColor: check_obj(obj.a); return SVal::i32(SortedSetStorage::read_u32(storage, obj.a, SortedSetStorage::kNodeColor));
        case F::EnumTree:
        case F::EnumVersion:
        case F::EnumStack:
        case F::EnumCurrent:
        case F::EnumReverse: {
            if (obj.kind == SKind::ByRef) {
                const auto rt = static_cast<RefTarget>(obj.sub);
                if (rt == RefTarget::RevEnumField) {
                    check_obj(obj.a);
                    if (f == F::EnumTree) return SVal::gc_ref(SortedSetStorage::read_ref(storage, obj.a, SortedSetStorage::kRevEnumTree));
                    if (f == F::EnumStack) return SVal::gc_ref(SortedSetStorage::read_ref(storage, obj.a, SortedSetStorage::kRevEnumStack));
                    if (f == F::EnumCurrent) return SVal::gc_ref(SortedSetStorage::read_ref(storage, obj.a, SortedSetStorage::kRevEnumCurrent));
                    if (f == F::EnumVersion) return SVal::i32(SortedSetStorage::read_u32(storage, obj.a, SortedSetStorage::kRevEnumVersion));
                    return SVal::i32(SortedSetStorage::read_u32(storage, obj.a, SortedSetStorage::kRevEnumReverse));
                }
                if (rt == RefTarget::BoxedEnumRef) {
                    check_obj(obj.a);
                    if (f == F::EnumTree) return SVal::gc_ref(SortedSetStorage::read_ref(storage, obj.a, SortedSetStorage::kBoxEnumTree));
                    if (f == F::EnumStack) return SVal::gc_ref(SortedSetStorage::read_ref(storage, obj.a, SortedSetStorage::kBoxEnumStack));
                    if (f == F::EnumCurrent) return SVal::gc_ref(SortedSetStorage::read_ref(storage, obj.a, SortedSetStorage::kBoxEnumCurrent));
                    if (f == F::EnumVersion) return SVal::i32(SortedSetStorage::read_u32(storage, obj.a, SortedSetStorage::kBoxEnumVersion));
                    return SVal::i32(SortedSetStorage::read_u32(storage, obj.a, SortedSetStorage::kBoxEnumReverse));
                }
                const SVal& ev = resolve_slot(obj);
                if (f == F::EnumTree) return SVal::gc_ref(ev.a);
                if (f == F::EnumVersion) return SVal::i32(ev.b);
                if (f == F::EnumStack) return SVal::gc_ref(ev.c);
                if (f == F::EnumCurrent) return SVal::gc_ref(ev.d);
                return SVal::i32(ev.e);
            }
            if (f == F::EnumTree) return SVal::gc_ref(obj.a);
            if (f == F::EnumVersion) return SVal::i32(obj.b);
            if (f == F::EnumStack) return SVal::gc_ref(obj.c);
            if (f == F::EnumCurrent) return SVal::gc_ref(obj.d);
            return SVal::i32(obj.e);
        }
        case F::ElemUniqueCount: return SVal::i32(obj.kind == SKind::ByRef ? resolve_slot(obj).a : obj.a);
        case F::ElemUnfoundCount: return SVal::i32(obj.kind == SKind::ByRef ? resolve_slot(obj).b : obj.b);
        case F::DispClearToRemove: {
            check_obj(obj.a);
            SVal l; l.kind = SKind::ListTmp; l.a = displays.at(obj.a - 1).a; return l;
        }
        case F::DispCopyIndex: check_obj(obj.a); return SVal::i32(displays.at(obj.a - 1).a);
        case F::DispCopyCount: check_obj(obj.a); return SVal::i32(displays.at(obj.a - 1).b);
        case F::DispCopyArray: check_obj(obj.a); return displays.at(obj.a - 1).arr;
        case F::RevState: check_obj(obj.a); return SVal::i32(SortedSetStorage::read_u32(storage, obj.a, SortedSetStorage::kRevState));
        case F::RevCurrent: check_obj(obj.a); return SVal::item(SortedSetStorage::read_u32(storage, obj.a, SortedSetStorage::kRevCurrent));
        case F::RevThreadId: check_obj(obj.a); return SVal::i32(SortedSetStorage::read_u32(storage, obj.a, SortedSetStorage::kRevThreadId));
        case F::RevThis: check_obj(obj.a); return SVal::gc_ref(SortedSetStorage::read_ref(storage, obj.a, SortedSetStorage::kRevThis));
        case F::BitHelperSpan: {
            const SVal& bh = obj.kind == SKind::ByRef ? resolve_slot(obj) : obj;
            SVal sp; sp.kind = SKind::SpanInt; sp.a = bh.a; sp.b = bh.b; sp.c = bh.c; return sp;
        }
        case F::StackArray: check_obj(obj.a); return SVal::gc_ref(SortedSetStorage::read_ref(storage, obj.a, SortedSetStorage::kStackArray));
        case F::StackSize: check_obj(obj.a); return SVal::i32(SortedSetStorage::read_u32(storage, obj.a, SortedSetStorage::kStackSizeField));
        case F::StackVersion: check_obj(obj.a); return SVal::i32(SortedSetStorage::read_u32(storage, obj.a, SortedSetStorage::kStackVersion));
        case F::TupleItem1: return SVal::gc_ref(obj.kind == SKind::ByRef ? resolve_slot(obj).a : obj.a);
        case F::TupleItem2: return SVal::gc_ref(obj.kind == SKind::ByRef ? resolve_slot(obj).b : obj.b);
        default: throw StorageError{3, "unsupported SortedSet field read"};
        }
    }

    void write_field(const SVal& obj, F f, const SVal& val, const LinkedSortedSet::CompiledBody& cur, uint32_t il) {
        auto check_obj = [&](uint32_t ref) {
            if (!ref) {
                emit_throw(cur, il);
                throw RaisedExc{{"System.NullReferenceException"}, cur.image, cur.fn.method->token, il};
            }
        };
        switch (f) {
        case F::SetRoot: check_obj(obj.a); SortedSetStorage::write_ref(storage, obj.a, SortedSetStorage::kSetRoot, val.a); break;
        case F::SetCount: check_obj(obj.a); SortedSetStorage::write_u32(storage, obj.a, SortedSetStorage::kSetCount, val.u32()); break;
        case F::SetVersion: check_obj(obj.a); SortedSetStorage::write_u32(storage, obj.a, SortedSetStorage::kSetVersion, val.u32()); break;
        case F::SetComparer: check_obj(obj.a); SortedSetStorage::write_u32(storage, obj.a, SortedSetStorage::kSetComparer, val.u32()); break;
        case F::SubUnderlying: check_obj(obj.a); SortedSetStorage::write_ref(storage, obj.a, SortedSetStorage::kSubUnderlying, val.a); break;
        case F::SubMin: check_obj(obj.a); SortedSetStorage::write_u32(storage, obj.a, SortedSetStorage::kSubMin, val.u32()); break;
        case F::SubMax: check_obj(obj.a); SortedSetStorage::write_u32(storage, obj.a, SortedSetStorage::kSubMax, val.u32()); break;
        case F::SubCountVersion: check_obj(obj.a); SortedSetStorage::write_u32(storage, obj.a, SortedSetStorage::kSubCountVer, val.u32()); break;
        case F::SubLBoundActive: {
            check_obj(obj.a);
            uint32_t fl = SortedSetStorage::read_u32(storage, obj.a, SortedSetStorage::kSubFlags);
            fl = (fl & ~1u) | (val.truthy() ? 1u : 0u);
            SortedSetStorage::write_u32(storage, obj.a, SortedSetStorage::kSubFlags, fl);
            break;
        }
        case F::SubUBoundActive: {
            check_obj(obj.a);
            uint32_t fl = SortedSetStorage::read_u32(storage, obj.a, SortedSetStorage::kSubFlags);
            fl = (fl & ~2u) | (val.truthy() ? 2u : 0u);
            SortedSetStorage::write_u32(storage, obj.a, SortedSetStorage::kSubFlags, fl);
            break;
        }
        case F::NodeItem: check_obj(obj.a); SortedSetStorage::write_u32(storage, obj.a, SortedSetStorage::kNodeItem, val.u32()); break;
        case F::NodeLeft: check_obj(obj.a); SortedSetStorage::write_ref(storage, obj.a, SortedSetStorage::kNodeLeft, val.a); break;
        case F::NodeRight: check_obj(obj.a); SortedSetStorage::write_ref(storage, obj.a, SortedSetStorage::kNodeRight, val.a); break;
        case F::NodeColor: check_obj(obj.a); SortedSetStorage::write_u32(storage, obj.a, SortedSetStorage::kNodeColor, val.u32()); break;
        case F::EnumTree:
        case F::EnumVersion:
        case F::EnumStack:
        case F::EnumCurrent:
        case F::EnumReverse: {
            if (obj.kind != SKind::ByRef) throw StorageError{3, "Enumerator stfld requires ByRef"};
            const auto rt = static_cast<RefTarget>(obj.sub);
            if (rt == RefTarget::RevEnumField) {
                check_obj(obj.a);
                if (f == F::EnumTree) SortedSetStorage::write_ref(storage, obj.a, SortedSetStorage::kRevEnumTree, val.a);
                else if (f == F::EnumStack) SortedSetStorage::write_ref(storage, obj.a, SortedSetStorage::kRevEnumStack, val.a);
                else if (f == F::EnumCurrent) SortedSetStorage::write_ref(storage, obj.a, SortedSetStorage::kRevEnumCurrent, val.a);
                else if (f == F::EnumVersion) SortedSetStorage::write_u32(storage, obj.a, SortedSetStorage::kRevEnumVersion, val.u32());
                else SortedSetStorage::write_u32(storage, obj.a, SortedSetStorage::kRevEnumReverse, val.truthy() ? 1u : 0u);
            } else if (rt == RefTarget::BoxedEnumRef) {
                check_obj(obj.a);
                if (f == F::EnumTree) SortedSetStorage::write_ref(storage, obj.a, SortedSetStorage::kBoxEnumTree, val.a);
                else if (f == F::EnumStack) SortedSetStorage::write_ref(storage, obj.a, SortedSetStorage::kBoxEnumStack, val.a);
                else if (f == F::EnumCurrent) SortedSetStorage::write_ref(storage, obj.a, SortedSetStorage::kBoxEnumCurrent, val.a);
                else if (f == F::EnumVersion) SortedSetStorage::write_u32(storage, obj.a, SortedSetStorage::kBoxEnumVersion, val.u32());
                else SortedSetStorage::write_u32(storage, obj.a, SortedSetStorage::kBoxEnumReverse, val.truthy() ? 1u : 0u);
            } else {
                SVal& ev = resolve_slot(obj);
                ev.kind = SKind::Enumerator;
                if (f == F::EnumTree) ev.a = val.a;
                else if (f == F::EnumVersion) ev.b = val.u32();
                else if (f == F::EnumStack) ev.c = val.a;
                else if (f == F::EnumCurrent) ev.d = val.a;
                else ev.e = val.truthy() ? 1u : 0u;
            }
            break;
        }
        case F::ElemUniqueCount: {
            SVal& ec = resolve_slot(obj); ec.kind = SKind::ElemCount; ec.a = val.u32(); break;
        }
        case F::ElemUnfoundCount: {
            SVal& ec = resolve_slot(obj); ec.kind = SKind::ElemCount; ec.b = val.u32(); break;
        }
        case F::DispClearToRemove: check_obj(obj.a); displays.at(obj.a - 1).a = val.a; break;
        case F::DispCopyIndex: check_obj(obj.a); displays.at(obj.a - 1).a = val.u32(); break;
        case F::DispCopyCount: check_obj(obj.a); displays.at(obj.a - 1).b = val.u32(); break;
        case F::DispCopyArray: check_obj(obj.a); displays.at(obj.a - 1).arr = val; break;
        case F::RevState: check_obj(obj.a); SortedSetStorage::write_u32(storage, obj.a, SortedSetStorage::kRevState, val.u32()); break;
        case F::RevCurrent: check_obj(obj.a); SortedSetStorage::write_u32(storage, obj.a, SortedSetStorage::kRevCurrent, val.u32()); break;
        case F::RevThreadId: check_obj(obj.a); SortedSetStorage::write_u32(storage, obj.a, SortedSetStorage::kRevThreadId, val.u32()); break;
        case F::RevThis: check_obj(obj.a); SortedSetStorage::write_ref(storage, obj.a, SortedSetStorage::kRevThis, val.a); break;
        case F::RevEnum: {
            check_obj(obj.a);
            SortedSetStorage::write_ref(storage, obj.a, SortedSetStorage::kRevEnumTree, val.a);
            SortedSetStorage::write_u32(storage, obj.a, SortedSetStorage::kRevEnumVersion, val.b);
            SortedSetStorage::write_ref(storage, obj.a, SortedSetStorage::kRevEnumStack, val.c);
            SortedSetStorage::write_ref(storage, obj.a, SortedSetStorage::kRevEnumCurrent, val.d);
            SortedSetStorage::write_u32(storage, obj.a, SortedSetStorage::kRevEnumReverse, val.e);
            break;
        }
        case F::BitHelperSpan: {
            SVal& bh = resolve_slot(obj);
            bh.kind = SKind::BitHelper;
            bh.a = val.a; bh.b = val.b; bh.c = val.c;
            break;
        }
        case F::StackArray: check_obj(obj.a); SortedSetStorage::write_ref(storage, obj.a, SortedSetStorage::kStackArray, val.a); break;
        case F::StackSize: check_obj(obj.a); SortedSetStorage::write_u32(storage, obj.a, SortedSetStorage::kStackSizeField, val.u32()); break;
        case F::StackVersion: check_obj(obj.a); SortedSetStorage::write_u32(storage, obj.a, SortedSetStorage::kStackVersion, val.u32()); break;
        default: throw StorageError{3, "unsupported SortedSet field write"};
        }
    }

    SVal invoke_service(uint16_t svc, bool is_newobj, std::vector<SVal>& call_args,
                        const LinkedSortedSet::CompiledBody& cur, const Instruction& ins) {
        const auto& sb = g.bodies[svc];
        // Handle delegate invoke and IEnumerable/IEnumerator dispatch to real BCL IL FIRST (before emitting "service").
        if (svc == B::SvcDelegateInvoke) {
            const SVal& dlg = call_args[0];
            if (dlg.kind != SKind::Delegate) throw StorageError{3, "invalid SortedSet delegate"};
            SVal target;
            if (dlg.sub == 1u) { target.kind = SKind::Display; target.a = dlg.a; }
            else { target = SVal::gc_ref(dlg.a); }
            return call_body(dlg.aux, {target, call_args[1]}, cur, ins);
        }
        if (svc == B::SvcEnumerableGetEnum) {
            const SVal& src = call_args[0];
            if (src.kind == SKind::Ref && src.a != 0) {
                const uint32_t tag = storage.type(src.a);
                if (is_sorted_rev_gc_tag(tag)) {
                    return call_body(B::RevGetEnumerator, {src}, cur, ins);
                }
                if (is_sorted_set_gc_tag(tag)) {
                    return call_body(B::SetInterfaceGetEnumerator, {src}, cur, ins);
                }
            }
            emit(*cur.image, cur.fn.method->token, ins.il, ins.operand, *sb.image, *sb.service_method, "service");
            ExtIterState st;
            if (src.kind == SKind::ExtIntArray) {
                if (!src.a) { emit_throw(cur, ins.il); throw RaisedExc{{"System.NullReferenceException"}, cur.image, cur.fn.method->token, ins.il}; }
                st.mode = 0; st.ref_id = src.a;
            } else if (src.kind == SKind::ExtStrArray) {
                if (!src.a) { emit_throw(cur, ins.il); throw RaisedExc{{"System.NullReferenceException"}, cur.image, cur.fn.method->token, ins.il}; }
                st.mode = 1; st.ref_id = src.a;
            } else if (src.kind == SKind::ExtContainer) {
                st.mode = 2; st.snapshot = snapshot_ext_container(static_cast<Kind>(src.sub), src.a);
            } else if (src.kind == SKind::ExtSeq) {
                st.mode = 2; st.snapshot = ext_seqs.at(src.a);
            } else if (src.kind == SKind::ArrayTmp) {
                st.mode = 2; if (src.a) st.snapshot = item_arrays.at(src.a - 1);
            } else {
                emit_throw(cur, ins.il);
                throw RaisedExc{{"System.NullReferenceException"}, cur.image, cur.fn.method->token, ins.il};
            }
            ext_iters.push_back(std::move(st));
            SVal it; it.kind = SKind::ExtIter; it.a = static_cast<uint32_t>(ext_iters.size()); return it;
        }
        if (svc == B::SvcEnumeratorMoveNext) {
            const SVal& it = call_args[0];
            if (it.kind == SKind::Ref && it.a != 0) {
                const uint32_t tag = storage.type(it.a);
                if (is_sorted_rev_gc_tag(tag)) return call_body(B::RevMoveNext, {it}, cur, ins);
                if (is_sorted_boxed_enum_gc_tag(tag)) {
                    SVal br; br.kind = SKind::ByRef; br.sub = static_cast<uint8_t>(RefTarget::BoxedEnumRef); br.a = it.a;
                    return call_body(B::EnumMoveNext, {br}, cur, ins);
                }
            }
            emit(*cur.image, cur.fn.method->token, ins.il, ins.operand, *sb.image, *sb.service_method, "service");
            if (it.kind != SKind::ExtIter || !it.a) {
                emit_throw(cur, ins.il);
                throw RaisedExc{{"System.NullReferenceException"}, cur.image, cur.fn.method->token, ins.il};
            }
            auto& st = ext_iters.at(it.a - 1);
            ++st.idx;
            int32_t len = 0;
            if (st.mode == 0) len = storage.length(st.ref_id);
            else if (st.mode == 1) len = strings.array_length(st.ref_id);
            else len = static_cast<int32_t>(st.snapshot.size());
            return SVal::i32(st.idx < len ? 1u : 0u);
        }
        if (svc == B::SvcEnumeratorCurrent) {
            const SVal& it = call_args[0];
            if (it.kind == SKind::Ref && it.a != 0) {
                const uint32_t tag = storage.type(it.a);
                if (is_sorted_rev_gc_tag(tag)) return call_body(B::RevGetCurrent, {it}, cur, ins);
                if (is_sorted_boxed_enum_gc_tag(tag)) {
                    SVal br; br.kind = SKind::ByRef; br.sub = static_cast<uint8_t>(RefTarget::BoxedEnumRef); br.a = it.a;
                    return call_body(B::EnumGetCurrent, {br}, cur, ins);
                }
            }
            emit(*cur.image, cur.fn.method->token, ins.il, ins.operand, *sb.image, *sb.service_method, "service");
            if (it.kind != SKind::ExtIter || !it.a) {
                emit_throw(cur, ins.il);
                throw RaisedExc{{"System.NullReferenceException"}, cur.image, cur.fn.method->token, ins.il};
            }
            const auto& st = ext_iters.at(it.a - 1);
            if (st.mode == 0) return SVal::item(static_cast<uint32_t>(storage.element(st.ref_id, st.idx)));
            if (st.mode == 1) return SVal::item(strings.element(st.ref_id, st.idx));
            return SVal::item(st.snapshot.at(static_cast<size_t>(st.idx)));
        }
        if (svc == B::SvcDisposableDispose) {
            const SVal& it = call_args[0];
            if (it.kind == SKind::Ref && it.a != 0) {
                const uint32_t tag = storage.type(it.a);
                if (is_sorted_rev_gc_tag(tag)) return call_body(B::RevDispose, {it}, cur, ins);
                if (is_sorted_boxed_enum_gc_tag(tag)) {
                    SVal br; br.kind = SKind::ByRef; br.sub = static_cast<uint8_t>(RefTarget::BoxedEnumRef); br.a = it.a;
                    return call_body(B::EnumDispose, {br}, cur, ins);
                }
            }
            emit(*cur.image, cur.fn.method->token, ins.il, ins.operand, *sb.image, *sb.service_method, "service");
            return {};
        }
        if (svc == B::SvcCollectionGetCount || svc == B::SvcNonGenCollectionGetCount) {
            const SVal& src = call_args[0];
            if (src.kind == SKind::Ref && src.a != 0 && is_sorted_set_gc_tag(storage.type(src.a))) {
                return call_body(B::SetGetCount, {src}, cur, ins);
            }
            emit(*cur.image, cur.fn.method->token, ins.il, ins.operand, *sb.image, *sb.service_method, "service");
            if (src.kind == SKind::ExtIntArray) return SVal::i32s(storage.length(src.a));
            if (src.kind == SKind::ExtStrArray) return SVal::i32s(strings.array_length(src.a));
            if (src.kind == SKind::ExtContainer) {
                const Kind k = static_cast<Kind>(src.sub);
                if (k == Kind::IntList) return SVal::i32s(int_lists.length(src.a));
                if (k == Kind::TextList) return SVal::i32s(static_cast<int32_t>(int_lists.items(src.a, 14u).size()));
                return SVal::i32s(int_lists.linear_length(src.a));
            }
            if (src.kind == SKind::ArrayTmp) return SVal::i32s(src.a ? static_cast<int32_t>(item_arrays.at(src.a - 1).size()) : 0);
            throw StorageError{3, "unsupported ICollection.Count receiver"};
        }
        if (svc == B::SvcCollectionCopyTo) {
            const SVal& src = call_args[0];
            if (src.kind == SKind::Ref && src.a != 0 && is_sorted_set_gc_tag(storage.type(src.a))) {
                return call_body(B::SetCopyTo2, {src, call_args[1], call_args[2]}, cur, ins);
            }
            emit(*cur.image, cur.fn.method->token, ins.il, ins.operand, *sb.image, *sb.service_method, "service");
            const SVal& dst = call_args[1];
            const int32_t off = call_args[2].s32();
            if (dst.kind != SKind::ArrayTmp || !dst.a) throw StorageError{3, "expected internal array in CopyTo"};
            auto& out = item_arrays.at(dst.a - 1);
            if (src.kind == SKind::ExtIntArray) {
                const int32_t len = storage.length(src.a);
                for (int32_t i = 0; i < len; ++i) out.at(static_cast<size_t>(off + i)) = static_cast<uint32_t>(storage.element(src.a, i));
            } else if (src.kind == SKind::ExtStrArray) {
                const int32_t len = strings.array_length(src.a);
                for (int32_t i = 0; i < len; ++i) out.at(static_cast<size_t>(off + i)) = strings.element(src.a, i);
            } else if (src.kind == SKind::ExtContainer) {
                const auto snap = snapshot_ext_container(static_cast<Kind>(src.sub), src.a);
                for (size_t i = 0; i < snap.size(); ++i) out.at(static_cast<size_t>(off) + i) = snap[i];
            }
            return {};
        }

        // Standard terminal service leaf: emit "service" audit event.
        emit(*cur.image, cur.fn.method->token, ins.il, ins.operand, *sb.image, *sb.service_method, "service");

        switch (svc) {
        case B::SvcObjectCtor: return {};
        case B::SvcObjectGetType: { SVal v; v.kind = SKind::TypeHandle; v.a = 1u; return v; }
        case B::SvcTypeOpEquality: return SVal::i32(call_args[0].a == call_args[1].a ? 1u : 0u);
        case B::SvcComparerDefault: return SVal::cmp(1u);
        case B::SvcStringCompare: return SVal::i32s(compare_strings(call_args[0].a, call_args[1].a));
        case B::SvcStringFormat3: return SVal::str(format_3(call_args[0].a, call_args[1], call_args[2]));
        case B::SvcCoreSrGetResourceString: {
            const uint32_t key_id = call_args[0].a;
            const std::u16string& key = key_id ? strings.text(key_id) : std::u16string{};
            const std::u16string res = linked_resource(*g.corelib_module, key);
            return SVal::str(strings.create(res));
        }
        case B::SvcResourceManagerGet: { SVal v; v.kind = SKind::ResMgr; v.a = 1u; return v; }
        case B::SvcResourceManagerGetString: {
            const uint32_t key_id = call_args[1].a;
            const std::u16string& key = key_id ? strings.text(key_id) : std::u16string{};
            const std::u16string res = linked_resource(*g.collections_module, g.collections_fx_sr_type, key);
            return SVal::str(strings.create(res));
        }
        case B::SvcArgNullCtor: {
            exceptions.push_back({"System.ArgumentNullException", 0u, call_args[0].a, false, 0u, 1u});
            SVal ex; ex.kind = SKind::Exception; ex.a = static_cast<uint32_t>(exceptions.size()); return ex;
        }
        case B::SvcArgOutOfRangeCtorParam: {
            exceptions.push_back({"System.ArgumentOutOfRangeException", 0u, call_args[0].a, false, 0u, 1u});
            SVal ex; ex.kind = SKind::Exception; ex.a = static_cast<uint32_t>(exceptions.size()); return ex;
        }
        case B::SvcArgOutOfRangeCtorActual: {
            const bool has_act = (call_args[1].kind == SKind::BoxedI32 || call_args[1].kind == SKind::I32);
            exceptions.push_back({"System.ArgumentOutOfRangeException", call_args[2].a, call_args[0].a,
                                  has_act, call_args[1].a, 3u});
            SVal ex; ex.kind = SKind::Exception; ex.a = static_cast<uint32_t>(exceptions.size()); return ex;
        }
        case B::SvcArgExceptionCtorMsg: {
            exceptions.push_back({"System.ArgumentException", call_args[0].a, 0u, false, 0u, 1u});
            SVal ex; ex.kind = SKind::Exception; ex.a = static_cast<uint32_t>(exceptions.size()); return ex;
        }
        case B::SvcArgExceptionCtorMsgParam: {
            exceptions.push_back({"System.ArgumentException", call_args[0].a, call_args[1].a, false, 0u, 2u});
            SVal ex; ex.kind = SKind::Exception; ex.a = static_cast<uint32_t>(exceptions.size()); return ex;
        }
        case B::SvcInvalidOpCtorMsg: {
            exceptions.push_back({"System.InvalidOperationException", call_args[0].a, 0u, false, 0u, 1u});
            SVal ex; ex.kind = SKind::Exception; ex.a = static_cast<uint32_t>(exceptions.size()); return ex;
        }
        case B::SvcRuntimeHelpersIsRef: return SVal::i32(1u); // Node and (Node, Node) contain references.
        case B::SvcArrayEmpty: {
            // EnumerableHelpers::ToArray returns empty T[] (ArrayTmp).
            item_arrays.emplace_back();
            SVal arr; arr.kind = SKind::ArrayTmp; arr.a = static_cast<uint32_t>(item_arrays.size()); return arr;
        }
        case B::SvcArrayResize: {
            const SVal& ref_arg = call_args[0];
            const int32_t new_len = call_args[1].s32();
            if (new_len < 0) throw StorageError{6, "System.ArgumentOutOfRangeException"};
            if (ref_arg.kind == SKind::ByRef && static_cast<RefTarget>(ref_arg.sub) == RefTarget::StackArrayField) {
                const uint32_t stk = ref_arg.a;
                const bool pair = (storage.type(stk) == sorted_pair_stack_tag);
                const uint32_t old_arr = SortedSetStorage::read_ref(storage, stk, SortedSetStorage::kStackArray);
                const uint32_t new_arr = SortedSetStorage::allocate_node_array(storage, new_len, pair);
                if (old_arr) {
                    const int32_t old_len = SortedSetStorage::node_array_len(storage, old_arr);
                    const int32_t copy_n = std::min(old_len, new_len);
                    for (int32_t i = 0; i < copy_n; ++i) {
                        if (pair) {
                            const auto p = SortedSetStorage::pair_array_get(storage, old_arr, i);
                            SortedSetStorage::pair_array_set(storage, new_arr, i, p.first, p.second);
                        } else {
                            SortedSetStorage::node_array_set(storage, new_arr, i, SortedSetStorage::node_array_get(storage, old_arr, i));
                        }
                    }
                }
                SortedSetStorage::write_ref(storage, stk, SortedSetStorage::kStackArray, new_arr);
                return {};
            }
            SVal& slot = resolve_slot(ref_arg);
            if (slot.kind == SKind::ArrayTmp) {
                std::vector<uint32_t> resized(static_cast<size_t>(new_len), 0u);
                if (slot.a) {
                    const auto& old = item_arrays.at(slot.a - 1);
                    const size_t n = std::min(old.size(), resized.size());
                    std::copy_n(old.begin(), n, resized.begin());
                }
                item_arrays.push_back(std::move(resized));
                slot.a = static_cast<uint32_t>(item_arrays.size());
                return {};
            }
            throw StorageError{3, "unsupported Array.Resize target in SortedSet"};
        }
        case B::SvcArrayClear: {
            const uint32_t arr = call_args[0].a;
            const int32_t idx = call_args[1].s32();
            const int32_t len = call_args[2].s32();
            if (arr) {
                const bool pair = (storage.type(arr) == sorted_pair_array_tag);
                for (int32_t i = 0; i < len; ++i) {
                    if (pair) SortedSetStorage::pair_array_set(storage, arr, idx + i, 0u, 0u);
                    else SortedSetStorage::node_array_set(storage, arr, idx + i, 0u);
                }
            }
            return {};
        }
        case B::SvcArrayGetMaxLength: return SVal::i32s(0x7fffffc7);
        case B::SvcArraySort: {
            const SVal& arr = call_args[0];
            const int32_t idx = call_args[1].s32();
            const int32_t len = call_args[2].s32();
            if (arr.kind != SKind::ArrayTmp || !arr.a) return {};
            auto& v = item_arrays.at(arr.a - 1);
            if (idx < 0 || len < 0 || static_cast<size_t>(idx) + static_cast<size_t>(len) > v.size())
                throw StorageError{6, "System.ArgumentOutOfRangeException"};
            auto first = v.begin() + idx;
            auto last = first + len;
            if (g.element == 8u) {
                std::sort(first, last, [](uint32_t x, uint32_t y) {
                    return interp::signed_bits(x) < interp::signed_bits(y);
                });
            } else {
                std::sort(first, last, [&](uint32_t x, uint32_t y) {
                    return compare_strings(x, y) < 0;
                });
            }
            return {};
        }
        case B::SvcLzcntIsSupported:
        case B::SvcX86BaseIsSupported:
            return SVal::i32(0u);
        case B::SvcRoSpanByteCtor: {
            SVal sp; sp.kind = SKind::RoSpanByte; sp.a = 0u; sp.b = call_args[1].u32(); return sp;
        }
        case B::SvcRoSpanByteGetItem: {
            const SVal& sp = call_args[0].kind == SKind::ByRef ? resolve_slot(call_args[0]) : call_args[0];
            const uint32_t idx = call_args[1].u32();
            if (idx >= sp.b || sp.a + idx >= 32u) throw StorageError{6, "System.IndexOutOfRangeException"};
            SVal br; br.kind = SKind::ByRef; br.sub = static_cast<uint8_t>(RefTarget::RoSpanByteElem);
            br.a = sp.a + idx; return br;
        }
        case B::SvcSpanIntCtor: {
            // new Span<int>(localloc_buf, len)
            SVal sp; sp.kind = SKind::SpanInt; sp.a = call_args[0].a; sp.b = 0u; sp.c = call_args[1].u32(); return sp;
        }
        case B::SvcSpanIntFromArray: {
            const uint32_t bid = call_args[0].a;
            const uint32_t len = bid ? static_cast<uint32_t>(int_buffers.at(bid - 1).size()) : 0u;
            SVal sp; sp.kind = SKind::SpanInt; sp.a = bid; sp.b = 0u; sp.c = len; return sp;
        }
        case B::SvcSpanIntSlice: {
            const SVal& sp = call_args[0].kind == SKind::ByRef ? resolve_slot(call_args[0]) : call_args[0];
            const uint32_t start = call_args[1].u32();
            const uint32_t len = call_args[2].u32();
            if (start > sp.c || len > sp.c - start) throw StorageError{6, "System.ArgumentOutOfRangeException"};
            SVal out; out.kind = SKind::SpanInt; out.a = sp.a; out.b = sp.b + start; out.c = len; return out;
        }
        case B::SvcSpanIntClear: {
            const SVal& sp = call_args[0].kind == SKind::ByRef ? resolve_slot(call_args[0]) : call_args[0];
            if (sp.a && sp.c) {
                auto& buf = int_buffers.at(sp.a - 1);
                for (uint32_t i = 0; i < sp.c; ++i) buf.at(sp.b + i) = 0;
            }
            return {};
        }
        case B::SvcSpanIntGetLength:
        case B::SvcRoSpanIntGetLength: {
            const SVal& sp = call_args[0].kind == SKind::ByRef ? resolve_slot(call_args[0]) : call_args[0];
            return SVal::i32(sp.c);
        }
        case B::SvcSpanIntGetItem:
        case B::SvcRoSpanIntGetItem: {
            const SVal& sp = call_args[0].kind == SKind::ByRef ? resolve_slot(call_args[0]) : call_args[0];
            const uint32_t idx = call_args[1].u32();
            if (idx >= sp.c) throw StorageError{6, "System.IndexOutOfRangeException"};
            SVal br; br.kind = SKind::ByRef; br.sub = static_cast<uint8_t>(RefTarget::SpanIntElem);
            br.a = sp.a; br.b = sp.b + idx; return br;
        }
        case B::SvcSpanIntToRoSpan: {
            SVal out; out.kind = SKind::RoSpanInt; out.a = call_args[0].a; out.b = call_args[0].b; out.c = call_args[0].c; return out;
        }
        case B::SvcEnvCurrentThreadId: return SVal::i32(1u);
        case B::SvcValueTupleCtor: {
            SVal p; p.kind = SKind::NodePair; p.a = call_args[0].a; p.b = call_args[1].a; return p;
        }
        case B::SvcDelegateCtor: {
            SVal d; d.kind = SKind::Delegate;
            d.a = call_args[0].a;
            d.sub = (call_args[0].kind == SKind::Display) ? 1u : 0u;
            d.aux = static_cast<uint16_t>(call_args[1].a);
            return d;
        }
        case B::SvcListCtor0:
        case B::SvcListCtorCap: {
            lists.emplace_back();
            if (svc == B::SvcListCtorCap && call_args[0].s32() > 0)
                lists.back().reserve(static_cast<size_t>(std::min(call_args[0].s32(), 65536)));
            SVal l; l.kind = SKind::ListTmp; l.a = static_cast<uint32_t>(lists.size()); return l;
        }
        case B::SvcListAdd: lists.at(call_args[0].a - 1).push_back(call_args[1].u32()); return {};
        case B::SvcListGetCount: return SVal::i32s(static_cast<int32_t>(lists.at(call_args[0].a - 1).size()));
        case B::SvcListGetItem: return SVal::item(lists.at(call_args[0].a - 1).at(static_cast<size_t>(call_args[1].s32())));
        case B::SvcListRemoveAt: {
            auto& v = lists.at(call_args[0].a - 1);
            v.erase(v.begin() + call_args[1].s32());
            return {};
        }
        case B::SvcListGetEnum: {
            SVal e; e.kind = SKind::ListEnum; e.a = call_args[0].a; e.b = 0u; e.c = 0u; return e;
        }
        case B::SvcListEnumMoveNext: {
            SVal& e = resolve_slot(call_args[0]);
            const auto& v = lists.at(e.a - 1);
            if (e.b < v.size()) { e.c = v[e.b++]; return SVal::i32(1u); }
            e.c = 0u; return SVal::i32(0u);
        }
        case B::SvcListEnumCurrent: {
            const SVal& e = resolve_slot(call_args[0]);
            return SVal::item(e.c);
        }
        case B::SvcListEnumDispose: return {};
        case B::SvcQueueCtor0: {
            queues.emplace_back();
            SVal q; q.kind = SKind::QueueTmp; q.a = static_cast<uint32_t>(queues.size()); return q;
        }
        case B::SvcQueueEnqueue: queues.at(call_args[0].a - 1).push_back(call_args[1].a); return {};
        case B::SvcQueueDequeue: {
            auto& q = queues.at(call_args[0].a - 1);
            const uint32_t node = q.front(); q.pop_front();
            return SVal::gc_ref(node);
        }
        case B::SvcQueueGetCount: return SVal::i32s(static_cast<int32_t>(queues.at(call_args[0].a - 1).size()));
        default:
            (void)is_newobj;
            throw StorageError{5, "unsupported SortedSet service leaf"};
        }
    }

    SVal call_body(uint16_t bid, std::vector<SVal> call_args,
                   const LinkedSortedSet::CompiledBody& caller, const Instruction& site_ins) {
        const auto& callee = g.bodies[bid];
        emit(*caller.image, caller.fn.method->token, site_ins.il, site_ins.operand,
             *callee.image, *callee.fn.method, "enter");
        try {
            SVal r = run_frame(bid, std::move(call_args));
            emit(*caller.image, caller.fn.method->token, site_ins.il, site_ins.operand,
                 *callee.image, *callee.fn.method, "return");
            return r;
        } catch (const RaisedExc&) {
            emit(*caller.image, caller.fn.method->token, site_ins.il, site_ins.operand,
                 *callee.image, *callee.fn.method, "unwind");
            throw;
        }
    }

    SVal run_frame(uint16_t bid, std::vector<SVal> call_args) {
        if (frames.size() >= max_depth) throw StorageError{7, "SortedSet call depth limit"};
        const auto& body = g.bodies[bid];
        const uint16_t frame_idx = static_cast<uint16_t>(frames.size());
        frames.emplace_back();
        auto& f = frames.back();
        f.body_id = bid;
        f.args = std::move(call_args);
        f.locals.resize(body.local_count);
        f.stack.reserve(body.max_stack + 4u);

        struct PopGuard {
            std::deque<SFrame>& fs;
            ~PopGuard() { fs.pop_back(); }
        } guard{frames};

        const auto& code = body.fn.code;
        uint32_t pc = 0;

        auto pop = [&]() -> SVal {
            if (f.stack.empty()) throw StorageError{3, "SortedSet IL stack underflow"};
            SVal v = f.stack.back();
            f.stack.pop_back();
            return v;
        };

        auto is_stack_pair = [&]() -> bool {
            return !f.args.empty() && f.args[0].kind == SKind::Ref && f.args[0].a != 0 &&
                   storage.type(f.args[0].a) == sorted_pair_stack_tag;
        };

        auto dispatch_exception = [&](const RaisedExc& ex, uint32_t cur_pc) -> bool {
            for (size_t hi = 0; hi < body.fn.handlers.size(); ++hi) {
                const auto& h = body.fn.handlers[hi];
                if (cur_pc < h.begin || cur_pc >= h.end) continue;
                if (h.catch_type != 0) {
                    if (std::string_view(ex.data.reason) == "System.Resources.MissingManifestResourceException") {
                        f.stack.clear();
                        exceptions.push_back(ex.data);
                        SVal ev; ev.kind = SKind::Exception; ev.a = static_cast<uint32_t>(exceptions.size());
                        f.stack.push_back(ev);
                        pc = h.handler;
                        return true;
                    }
                } else {
                    f.stack.clear();
                    f.has_pending_exc = true;
                    f.pending_exc = ex;
                    f.pending_finally.push_back({static_cast<uint32_t>(hi), true, 0u});
                    pc = h.handler;
                    return true;
                }
            }
            return false;
        };

        while (pc < code.size()) {
            charge(1);
            const auto& ins = code[pc];
            const uint32_t op = ins.op;
            try {
                switch (op) {
                case 0x00: ++pc; break; // nop
                case 0x02: case 0x03: case 0x04: case 0x05:
                case 0x0e:
                    f.stack.push_back(f.args.at(ins.operand));
                    ++pc; break;
                case 0x0f: { // ldarga.s
                    SVal br; br.kind = SKind::ByRef; br.sub = static_cast<uint8_t>(RefTarget::FrameArg);
                    br.aux = frame_idx; br.a = ins.operand;
                    f.stack.push_back(br);
                    ++pc; break;
                }
                case 0x10: // starg.s
                    f.args.at(ins.operand) = pop();
                    ++pc; break;
                case 0x06: case 0x07: case 0x08: case 0x09:
                case 0x11:
                    f.stack.push_back(f.locals.at(ins.operand));
                    ++pc; break;
                case 0x12: { // ldloca.s
                    SVal br; br.kind = SKind::ByRef; br.sub = static_cast<uint8_t>(RefTarget::FrameLocal);
                    br.aux = frame_idx; br.a = ins.operand;
                    f.stack.push_back(br);
                    ++pc; break;
                }
                case 0x0a: case 0x0b: case 0x0c: case 0x0d:
                case 0x13:
                    f.locals.at(ins.operand) = pop();
                    ++pc; break;
                case 0x14: f.stack.push_back(SVal::null_ref()); ++pc; break;
                case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b:
                case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20:
                    f.stack.push_back(SVal::i32(ins.operand));
                    ++pc; break;
                case 0x25: { // dup
                    if (f.stack.empty()) throw StorageError{3, "dup underflow"};
                    f.stack.push_back(f.stack.back());
                    ++pc; break;
                }
                case 0x26: (void)pop(); ++pc; break; // pop
                case 0x2a: { // ret
                    return body.has_return ? pop() : SVal{};
                }
                case 0x2b: case 0x38: pc = ins.target; break;
                case 0x2c: case 0x39: { const SVal v = pop(); pc = !v.truthy() ? ins.target : (pc + 1); break; }
                case 0x2d: case 0x3a: { const SVal v = pop(); pc = v.truthy() ? ins.target : (pc + 1); break; }
                case 0x2e: case 0x3b: {
                    const SVal y = pop(), x = pop();
                    const bool eq = (x.kind == SKind::I64 || y.kind == SKind::I64) ? (x.u64() == y.u64()) : (x.u32() == y.u32());
                    pc = eq ? ins.target : (pc + 1); break;
                }
                case 0x2f: case 0x3c: {
                    const SVal y = pop(), x = pop();
                    const bool ge = (x.kind == SKind::I64 || y.kind == SKind::I64) ? (x.s64() >= y.s64()) : (x.s32() >= y.s32());
                    pc = ge ? ins.target : (pc + 1); break;
                }
                case 0x30: case 0x3d: {
                    const SVal y = pop(), x = pop();
                    const bool gt = (x.kind == SKind::I64 || y.kind == SKind::I64) ? (x.s64() > y.s64()) : (x.s32() > y.s32());
                    pc = gt ? ins.target : (pc + 1); break;
                }
                case 0x31: case 0x3e: {
                    const SVal y = pop(), x = pop();
                    const bool le = (x.kind == SKind::I64 || y.kind == SKind::I64) ? (x.s64() <= y.s64()) : (x.s32() <= y.s32());
                    pc = le ? ins.target : (pc + 1); break;
                }
                case 0x32: case 0x3f: {
                    const SVal y = pop(), x = pop();
                    const bool lt = (x.kind == SKind::I64 || y.kind == SKind::I64) ? (x.s64() < y.s64()) : (x.s32() < y.s32());
                    pc = lt ? ins.target : (pc + 1); break;
                }
                case 0x33: case 0x40: {
                    const SVal y = pop(), x = pop();
                    const bool ne = (x.kind == SKind::I64 || y.kind == SKind::I64) ? (x.u64() != y.u64()) : (x.u32() != y.u32());
                    pc = ne ? ins.target : (pc + 1); break;
                }
                case 0x34: case 0x41: {
                    const SVal y = pop(), x = pop();
                    const bool ge = (x.kind == SKind::I64 || y.kind == SKind::I64) ? (x.u64() >= y.u64()) : (x.u32() >= y.u32());
                    pc = ge ? ins.target : (pc + 1); break;
                }
                case 0x35: case 0x42: {
                    const SVal y = pop(), x = pop();
                    const bool gt = (x.kind == SKind::I64 || y.kind == SKind::I64) ? (x.u64() > y.u64()) : (x.u32() > y.u32());
                    pc = gt ? ins.target : (pc + 1); break;
                }
                case 0x36: case 0x43: {
                    const SVal y = pop(), x = pop();
                    const bool le = (x.kind == SKind::I64 || y.kind == SKind::I64) ? (x.u64() <= y.u64()) : (x.u32() <= y.u32());
                    pc = le ? ins.target : (pc + 1); break;
                }
                case 0x37: case 0x44: {
                    const SVal y = pop(), x = pop();
                    const bool lt = (x.kind == SKind::I64 || y.kind == SKind::I64) ? (x.u64() < y.u64()) : (x.u32() < y.u32());
                    pc = lt ? ins.target : (pc + 1); break;
                }
                case 0x45: { // switch
                    const uint32_t idx = pop().u32();
                    pc = idx < ins.targets.size() ? ins.targets[idx] : (pc + 1);
                    break;
                }
                case 0x47: { // ldind.u1
                    const SVal addr = pop();
                    if (addr.kind != SKind::ByRef || static_cast<RefTarget>(addr.sub) != RefTarget::RoSpanByteElem)
                        throw StorageError{3, "invalid ldind.u1 in SortedSet"};
                    f.stack.push_back(SVal::i32(g.log2_debruijn.at(addr.a)));
                    ++pc; break;
                }
                case 0x4a: { // ldind.i4
                    const SVal addr = pop();
                    if (addr.kind == SKind::ByRef && static_cast<RefTarget>(addr.sub) == RefTarget::SpanIntElem) {
                        f.stack.push_back(SVal::i32s(int_buffers.at(addr.a - 1).at(addr.b)));
                    } else {
                        f.stack.push_back(SVal::i32(resolve_slot(addr).u32()));
                    }
                    ++pc; break;
                }
                case 0x50: { // ldind.ref
                    const SVal addr = pop();
                    f.stack.push_back(resolve_slot(addr));
                    ++pc; break;
                }
                case 0x51: { // stind.ref
                    const SVal val = pop();
                    const SVal addr = pop();
                    resolve_slot(addr) = val;
                    ++pc; break;
                }
                case 0x54: { // stind.i4
                    const SVal val = pop();
                    const SVal addr = pop();
                    if (addr.kind == SKind::ByRef && static_cast<RefTarget>(addr.sub) == RefTarget::SpanIntElem) {
                        int_buffers.at(addr.a - 1).at(addr.b) = val.s32();
                    } else {
                        resolve_slot(addr) = SVal::i32(val.u32());
                    }
                    ++pc; break;
                }
                case 0x58: { const SVal y = pop(), x = pop(); f.stack.push_back(SVal::i32(x.u32() + y.u32())); ++pc; break; }
                case 0x59: { const SVal y = pop(), x = pop(); f.stack.push_back(SVal::i32(x.u32() - y.u32())); ++pc; break; }
                case 0x5a: { const SVal y = pop(), x = pop(); f.stack.push_back(SVal::i32(x.u32() * y.u32())); ++pc; break; }
                case 0x5b: {
                    const int32_t y = pop().s32(), x = pop().s32();
                    if (!y) throw StorageError{6, "System.DivideByZeroException"};
                    f.stack.push_back(SVal::i32s(x == INT32_MIN && y == -1 ? INT32_MIN : (x / y)));
                    ++pc; break;
                }
                case 0x5c: {
                    const uint32_t y = pop().u32(), x = pop().u32();
                    if (!y) throw StorageError{6, "System.DivideByZeroException"};
                    f.stack.push_back(SVal::i32(x / y));
                    ++pc; break;
                }
                case 0x5d: {
                    const int32_t y = pop().s32(), x = pop().s32();
                    if (!y) throw StorageError{6, "System.DivideByZeroException"};
                    f.stack.push_back(SVal::i32s(x == INT32_MIN && y == -1 ? 0 : (x % y)));
                    ++pc; break;
                }
                case 0x5e: {
                    const uint32_t y = pop().u32(), x = pop().u32();
                    if (!y) throw StorageError{6, "System.DivideByZeroException"};
                    f.stack.push_back(SVal::i32(x % y));
                    ++pc; break;
                }
                case 0x5f: { const SVal y = pop(), x = pop(); f.stack.push_back(SVal::i32(x.u32() & y.u32())); ++pc; break; }
                case 0x60: { const SVal y = pop(), x = pop(); f.stack.push_back(SVal::i32(x.u32() | y.u32())); ++pc; break; }
                case 0x61: { const SVal y = pop(), x = pop(); f.stack.push_back(SVal::i32(x.u32() ^ y.u32())); ++pc; break; }
                case 0x62: { const uint32_t y = pop().u32() & 31u, x = pop().u32(); f.stack.push_back(SVal::i32(x << y)); ++pc; break; }
                case 0x63: { const uint32_t y = pop().u32() & 31u; const int32_t x = pop().s32(); f.stack.push_back(SVal::i32s(x >> y)); ++pc; break; }
                case 0x64: { const uint32_t y = pop().u32() & 31u, x = pop().u32(); f.stack.push_back(SVal::i32(x >> y)); ++pc; break; }
                case 0x69: case 0x6d: { f.stack.push_back(SVal::i32(pop().u32())); ++pc; break; }
                case 0x6a: { f.stack.push_back(SVal::i64(static_cast<uint64_t>(pop().s64()))); ++pc; break; }
                case 0x6e: case 0xe0: { f.stack.push_back(SVal::i64(pop().u64())); ++pc; break; }
                case 0x72: { // ldstr
                    f.stack.push_back(SVal::str(strings.create(body.strings.at(pc))));
                    ++pc; break;
                }
                case 0x74: { // castclass
                    const SVal v = pop();
                    const T ts = body.types[pc];
                    if (ts == T::TypeTreeSubSet && v.a != 0 &&
                        !(v.kind == SKind::Ref && is_sorted_subset_gc_tag(storage.type(v.a)))) {
                        emit_throw(body, ins.il);
                        throw RaisedExc{{"System.InvalidCastException"}, body.image, body.fn.method->token, ins.il};
                    }
                    f.stack.push_back(v);
                    ++pc; break;
                }
                case 0x75: { // isinst
                    const SVal v = pop();
                    const T ts = body.types[pc];
                    bool ok = false;
                    if (v.truthy()) {
                        if (ts == T::TypeSortedSet) {
                            ok = (v.kind == SKind::Ref && is_sorted_set_gc_tag(storage.type(v.a)));
                        } else if (ts == T::TypeTreeSubSet) {
                            ok = (v.kind == SKind::Ref && is_sorted_subset_gc_tag(storage.type(v.a)));
                        } else if (ts == T::TypeICollectionGeneric) {
                            ok = (v.kind == SKind::Ref && is_sorted_set_gc_tag(storage.type(v.a))) ||
                                 v.kind == SKind::ExtIntArray || v.kind == SKind::ExtStrArray ||
                                 v.kind == SKind::ArrayTmp ||
                                 (v.kind == SKind::ExtContainer &&
                                  (static_cast<Kind>(v.sub) == Kind::IntList ||
                                   static_cast<Kind>(v.sub) == Kind::IntHashSet ||
                                   static_cast<Kind>(v.sub) == Kind::IntCollection ||
                                   static_cast<Kind>(v.sub) == Kind::TextList));
                        } else if (ts == T::TypeICollectionNonGen) {
                            ok = (v.kind == SKind::Ref && is_sorted_set_gc_tag(storage.type(v.a))) ||
                                 v.kind == SKind::ExtIntArray || v.kind == SKind::ExtStrArray ||
                                 v.kind == SKind::ArrayTmp || v.kind == SKind::ExtContainer;
                        }
                    }
                    f.stack.push_back(ok ? v : SVal::null_ref());
                    ++pc; break;
                }
                case 0x7a: { // throw
                    const SVal ex = pop();
                    emit_throw(body, ins.il);
                    if (ex.kind != SKind::Exception || !ex.a) {
                        throw RaisedExc{{"System.NullReferenceException"}, body.image, body.fn.method->token, ins.il};
                    }
                    throw RaisedExc{exceptions.at(ex.a - 1), body.image, body.fn.method->token, ins.il};
                }
                case 0x7b: { // ldfld
                    const SVal obj = pop();
                    f.stack.push_back(read_field(obj, body.fields[pc], body, ins.il));
                    ++pc; break;
                }
                case 0x7c: { // ldflda
                    const SVal obj = pop();
                    const F fld = body.fields[pc];
                    if (fld == F::RevEnum) {
                        SVal br; br.kind = SKind::ByRef; br.sub = static_cast<uint8_t>(RefTarget::RevEnumField);
                        br.a = obj.a; f.stack.push_back(br);
                    } else if (fld == F::StackArray) {
                        SVal br; br.kind = SKind::ByRef; br.sub = static_cast<uint8_t>(RefTarget::StackArrayField);
                        br.a = obj.a; f.stack.push_back(br);
                    } else {
                        throw StorageError{3, "unsupported ldflda in SortedSet"};
                    }
                    ++pc; break;
                }
                case 0x7d: { // stfld
                    const SVal val = pop();
                    const SVal obj = pop();
                    write_field(obj, body.fields[pc], val, body, ins.il);
                    ++pc; break;
                }
                case 0x7e: { // ldsfld
                    const F fld = body.fields[pc];
                    if (fld == F::SrUsingKeys || fld == F::CoreSrUsingKeys) {
                        f.stack.push_back(SVal::i32(0u));
                    } else {
                        throw StorageError{3, "unsupported ldsfld in SortedSet"};
                    }
                    ++pc; break;
                }
                case 0x7f: { // ldsflda
                    const F fld = body.fields[pc];
                    if (fld == F::Log2DeBruijnRva) {
                        f.stack.push_back(SVal::i32(1u));
                    } else {
                        throw StorageError{3, "unsupported ldsflda in SortedSet"};
                    }
                    ++pc; break;
                }
                case 0x81: { // stobj
                    const SVal val = pop();
                    const SVal addr = pop();
                    resolve_slot(addr) = val;
                    ++pc; break;
                }
                case 0x8c: { // box
                    const SVal v = pop();
                    const T ts = body.types[pc];
                    if (ts == T::TypeEnumerator) {
                        const uint32_t box_id = SortedSetStorage::allocate_boxed_enum(storage, g.element);
                        SortedSetStorage::write_ref(storage, box_id, SortedSetStorage::kBoxEnumTree, v.a);
                        SortedSetStorage::write_u32(storage, box_id, SortedSetStorage::kBoxEnumVersion, v.b);
                        SortedSetStorage::write_ref(storage, box_id, SortedSetStorage::kBoxEnumStack, v.c);
                        SortedSetStorage::write_ref(storage, box_id, SortedSetStorage::kBoxEnumCurrent, v.d);
                        SortedSetStorage::write_u32(storage, box_id, SortedSetStorage::kBoxEnumReverse, v.e);
                        f.stack.push_back(SVal::gc_ref(box_id));
                    } else if (ts == T::TypeInt32) {
                        f.stack.push_back(SVal::boxed_i32(v.u32()));
                    } else if (ts == T::TypeItem) {
                        if (bid == B::CoreArgOutOfRangeThrowNegative) {
                            f.stack.push_back(SVal::boxed_i32(v.u32()));
                        } else if (g.element == 8u) {
                            f.stack.push_back(SVal::boxed_i32(v.u32()));
                        } else {
                            f.stack.push_back(SVal::str(v.a));
                        }
                    } else {
                        throw StorageError{3, "unsupported box in SortedSet"};
                    }
                    ++pc; break;
                }
                case 0x8d: { // newarr
                    const int32_t len = pop().s32();
                    if (len < 0) {
                        emit_throw(body, ins.il);
                        throw RaisedExc{{"System.OverflowException"}, body.image, body.fn.method->token, ins.il};
                    }
                    const T ts = body.types[pc];
                    if (ts == T::TypeInt32) {
                        if (len > 1048576) throw StorageError{7, "SortedSet BitHelper array limit"};
                        int_buffers.emplace_back(static_cast<size_t>(len), 0);
                        SVal arr; arr.kind = SKind::IntBufArray; arr.a = static_cast<uint32_t>(int_buffers.size());
                        f.stack.push_back(arr);
                    } else if (ts == T::TypeItem && bid == B::StackCtorCap) {
                        const uint32_t arr = SortedSetStorage::allocate_node_array(storage, len, is_stack_pair());
                        f.stack.push_back(SVal::gc_ref(arr));
                    } else if (ts == T::TypeItem) {
                        if (len > 1048576) throw StorageError{7, "SortedSet temp array limit"};
                        item_arrays.emplace_back(static_cast<size_t>(len), 0u);
                        SVal arr; arr.kind = SKind::ArrayTmp; arr.a = static_cast<uint32_t>(item_arrays.size());
                        f.stack.push_back(arr);
                    } else {
                        throw StorageError{3, "unsupported newarr in SortedSet"};
                    }
                    ++pc; break;
                }
                case 0x8e: { // ldlen
                    const SVal arr = pop();
                    if (!arr.a) {
                        emit_throw(body, ins.il);
                        throw RaisedExc{{"System.NullReferenceException"}, body.image, body.fn.method->token, ins.il};
                    }
                    if (arr.kind == SKind::Ref) {
                        f.stack.push_back(SVal::i32s(SortedSetStorage::node_array_len(storage, arr.a)));
                    } else if (arr.kind == SKind::ArrayTmp) {
                        f.stack.push_back(SVal::i32s(static_cast<int32_t>(item_arrays.at(arr.a - 1).size())));
                    } else if (arr.kind == SKind::ExtIntArray) {
                        f.stack.push_back(SVal::i32s(storage.length(arr.a)));
                    } else if (arr.kind == SKind::ExtStrArray) {
                        f.stack.push_back(SVal::i32s(strings.array_length(arr.a)));
                    } else if (arr.kind == SKind::IntBufArray) {
                        f.stack.push_back(SVal::i32s(static_cast<int32_t>(int_buffers.at(arr.a - 1).size())));
                    } else {
                        throw StorageError{3, "unsupported ldlen in SortedSet"};
                    }
                    ++pc; break;
                }
                case 0xa3: { // ldelem
                    const int32_t idx = pop().s32();
                    const SVal arr = pop();
                    if (!arr.a) {
                        emit_throw(body, ins.il);
                        throw RaisedExc{{"System.NullReferenceException"}, body.image, body.fn.method->token, ins.il};
                    }
                    if (arr.kind == SKind::Ref) {
                        if (storage.type(arr.a) == sorted_pair_array_tag) {
                            const auto p = SortedSetStorage::pair_array_get(storage, arr.a, idx);
                            SVal nv; nv.kind = SKind::NodePair; nv.a = p.first; nv.b = p.second;
                            f.stack.push_back(nv);
                        } else {
                            f.stack.push_back(SVal::gc_ref(SortedSetStorage::node_array_get(storage, arr.a, idx)));
                        }
                    } else if (arr.kind == SKind::ArrayTmp) {
                        f.stack.push_back(SVal::item(item_arrays.at(arr.a - 1).at(static_cast<size_t>(idx))));
                    } else if (arr.kind == SKind::ExtIntArray) {
                        f.stack.push_back(SVal::item(static_cast<uint32_t>(storage.element(arr.a, idx))));
                    } else if (arr.kind == SKind::ExtStrArray) {
                        f.stack.push_back(SVal::item(strings.element(arr.a, idx)));
                    } else {
                        throw StorageError{3, "unsupported ldelem in SortedSet"};
                    }
                    ++pc; break;
                }
                case 0xa4: { // stelem
                    const SVal val = pop();
                    const int32_t idx = pop().s32();
                    const SVal arr = pop();
                    if (!arr.a) {
                        emit_throw(body, ins.il);
                        throw RaisedExc{{"System.NullReferenceException"}, body.image, body.fn.method->token, ins.il};
                    }
                    if (arr.kind == SKind::Ref) {
                        if (storage.type(arr.a) == sorted_pair_array_tag) {
                            SortedSetStorage::pair_array_set(storage, arr.a, idx, val.a, val.b);
                        } else {
                            SortedSetStorage::node_array_set(storage, arr.a, idx, val.a);
                        }
                    } else if (arr.kind == SKind::ArrayTmp) {
                        item_arrays.at(arr.a - 1).at(static_cast<size_t>(idx)) = val.u32();
                    } else if (arr.kind == SKind::ExtIntArray) {
                        storage.set_element(arr.a, idx, val.s32());
                    } else if (arr.kind == SKind::ExtStrArray) {
                        strings.set_element(arr.a, idx, val.a);
                    } else {
                        throw StorageError{3, "unsupported stelem in SortedSet"};
                    }
                    ++pc; break;
                }
                case 0xfe01: { const SVal y = pop(), x = pop(); f.stack.push_back(SVal::i32(x.u32() == y.u32() ? 1u : 0u)); ++pc; break; }
                case 0xfe02: { const SVal y = pop(), x = pop(); f.stack.push_back(SVal::i32(x.s32() > y.s32() ? 1u : 0u)); ++pc; break; }
                case 0xfe03: { const SVal y = pop(), x = pop(); f.stack.push_back(SVal::i32(x.u32() > y.u32() ? 1u : 0u)); ++pc; break; }
                case 0xfe04: { const SVal y = pop(), x = pop(); f.stack.push_back(SVal::i32(x.s32() < y.s32() ? 1u : 0u)); ++pc; break; }
                case 0xfe05: { const SVal y = pop(), x = pop(); f.stack.push_back(SVal::i32(x.u32() < y.u32() ? 1u : 0u)); ++pc; break; }
                case 0xfe06: { // ldftn
                    f.stack.push_back(SVal::i32(body.calls[pc]));
                    ++pc; break;
                }
                case 0xfe0f: { // localloc
                    const uint64_t bytes = pop().u64();
                    if (bytes > 65536u) throw StorageError{7, "SortedSet localloc limit"};
                    const size_t ints = static_cast<size_t>((bytes + 3u) / 4u);
                    int_buffers.emplace_back(ints, 0);
                    SVal buf; buf.kind = SKind::IntBufArray; buf.a = static_cast<uint32_t>(int_buffers.size());
                    f.stack.push_back(buf);
                    ++pc; break;
                }
                case 0xfe15: { // initobj
                    const SVal addr = pop();
                    const T ts = body.types[pc];
                    if (ts == T::TypeEnumerator && addr.kind == SKind::ByRef &&
                        static_cast<RefTarget>(addr.sub) == RefTarget::RevEnumField) {
                        SortedSetStorage::write_ref(storage, addr.a, SortedSetStorage::kRevEnumTree, 0u);
                        SortedSetStorage::write_ref(storage, addr.a, SortedSetStorage::kRevEnumStack, 0u);
                        SortedSetStorage::write_ref(storage, addr.a, SortedSetStorage::kRevEnumCurrent, 0u);
                        SortedSetStorage::write_u32(storage, addr.a, SortedSetStorage::kRevEnumVersion, 0u);
                        SortedSetStorage::write_u32(storage, addr.a, SortedSetStorage::kRevEnumReverse, 0u);
                    } else if (ts == T::TypeItem) {
                        if (bid == B::StackPop || bid == B::StackTryPop) {
                            resolve_slot(addr) = is_stack_pair() ? SVal{SKind::NodePair} : SVal::null_ref();
                        } else {
                            resolve_slot(addr) = SVal::item(0u);
                        }
                    } else if (ts == T::TypeEnumerator) {
                        resolve_slot(addr) = SVal{SKind::Enumerator};
                    } else {
                        resolve_slot(addr) = SVal{};
                    }
                    ++pc; break;
                }
                case 0xdd: case 0xde: { // leave / leave.s
                    f.stack.clear();
                    const uint32_t target = ins.target;
                    bool entered_finally = false;
                    for (size_t hi = 0; hi < body.fn.handlers.size(); ++hi) {
                        const auto& h = body.fn.handlers[hi];
                        if (h.catch_type == 0 && pc >= h.begin && pc < h.end &&
                            (target < h.begin || target >= h.end)) {
                            f.pending_finally.push_back({static_cast<uint32_t>(hi), false, target});
                            pc = h.handler;
                            entered_finally = true;
                            break;
                        }
                    }
                    if (!entered_finally) pc = target;
                    break;
                }
                case 0xdc: { // endfinally
                    if (f.pending_finally.empty()) throw StorageError{3, "unexpected endfinally"};
                    const ActiveFinally af = f.pending_finally.back();
                    f.pending_finally.pop_back();
                    f.stack.clear();
                    const uint32_t done_end = body.fn.handlers[af.handler_idx].handler_end;
                    if (af.unwinding) {
                        const RaisedExc ex = f.pending_exc;
                        f.has_pending_exc = false;
                        // Look for enclosing outer handlers covering this try block.
                        bool handled = false;
                        for (size_t hi = af.handler_idx + 1; hi < body.fn.handlers.size(); ++hi) {
                            const auto& h = body.fn.handlers[hi];
                            if (done_end <= h.begin || done_end > h.end) continue;
                            if (h.catch_type == 0) {
                                f.has_pending_exc = true;
                                f.pending_exc = ex;
                                f.pending_finally.push_back({static_cast<uint32_t>(hi), true, 0u});
                                pc = h.handler;
                                handled = true;
                                break;
                            }
                        }
                        if (!handled) throw ex;
                    } else {
                        const uint32_t target = af.leave_target;
                        bool entered = false;
                        for (size_t hi = af.handler_idx + 1; hi < body.fn.handlers.size(); ++hi) {
                            const auto& h = body.fn.handlers[hi];
                            if (h.catch_type == 0 && done_end > h.begin && done_end <= h.end &&
                                (target < h.begin || target >= h.end)) {
                                f.pending_finally.push_back({static_cast<uint32_t>(hi), false, target});
                                pc = h.handler;
                                entered = true;
                                break;
                            }
                        }
                        if (!entered) pc = target;
                    }
                    break;
                }
                case 0x28: case 0x6f: case 0x73: { // call / callvirt / newobj
                    uint16_t callee = body.calls[pc];
                    const bool is_newobj = (op == 0x73);
                    const uint16_t argc = g.bodies[callee].arg_count;
                    const uint16_t take_n = is_newobj ? static_cast<uint16_t>(argc - 1u) : argc;
                    std::vector<SVal> cargs(take_n);
                    for (int32_t i = static_cast<int32_t>(take_n) - 1; i >= 0; --i) {
                        cargs[static_cast<size_t>(i)] = pop();
                    }
                    if (is_newobj) {
                        if (callee >= B::FirstService) {
                            f.stack.push_back(invoke_service(callee, true, cargs, body, ins));
                            ++pc; break;
                        }
                        // Allocate object or struct for IL constructor.
                        SVal created{};
                        bool value_ctor = false;
                        uint32_t scratch_idx = 0;
                        if (callee >= B::SetCtorDefault && callee <= B::SetCtorEnumerableComparer) {
                            created = SVal::gc_ref(SortedSetStorage::allocate_set(storage, g.element));
                        } else if (callee == B::SubCtor) {
                            created = SVal::gc_ref(SortedSetStorage::allocate_subset(storage, g.element));
                        } else if (callee == B::NodeCtor) {
                            created = SVal::gc_ref(SortedSetStorage::allocate_node(storage, g.element));
                        } else if (callee == B::RevCtor) {
                            created = SVal::gc_ref(SortedSetStorage::allocate_reverse(storage, g.element));
                        } else if (callee == B::StackCtorCap) {
                            const bool pair = (body.types[pc] == T::TypeNodePair);
                            created = SVal::gc_ref(SortedSetStorage::allocate_node_stack(storage, pair));
                        } else if (callee == B::DispClearCtor || callee == B::DispCopyToCtor) {
                            displays.emplace_back();
                            created.kind = SKind::Display;
                            created.a = static_cast<uint32_t>(displays.size());
                        } else if (callee == B::EnumCtor1 || callee == B::EnumCtor2) {
                            value_ctor = true;
                            scratch_idx = static_cast<uint32_t>(scratch.size());
                            scratch.push_back(SVal{SKind::Enumerator});
                            created.kind = SKind::ByRef;
                            created.sub = static_cast<uint8_t>(RefTarget::ScratchSlot);
                            created.a = scratch_idx;
                        } else if (callee == B::BitHelperCtor) {
                            value_ctor = true;
                            scratch_idx = static_cast<uint32_t>(scratch.size());
                            scratch.push_back(SVal{SKind::BitHelper});
                            created.kind = SKind::ByRef;
                            created.sub = static_cast<uint8_t>(RefTarget::ScratchSlot);
                            created.a = scratch_idx;
                        } else {
                            throw StorageError{5, "unsupported newobj target in SortedSet"};
                        }
                        std::vector<SVal> full_args;
                        full_args.reserve(argc);
                        full_args.push_back(created);
                        for (auto& a : cargs) full_args.push_back(std::move(a));
                        (void)call_body(callee, std::move(full_args), body, ins);
                        if (value_ctor) {
                            SVal val_out = scratch[scratch_idx];
                            scratch.pop_back();
                            f.stack.push_back(val_out);
                        } else {
                            f.stack.push_back(created);
                        }
                        ++pc; break;
                    }
                    // call or callvirt
                    if (callee >= B::FirstService) {
                        SVal res = invoke_service(callee, false, cargs, body, ins);
                        if (g.bodies[callee].has_return) f.stack.push_back(res);
                        ++pc; break;
                    }
                    // Null check on callvirt instance receiver (except value-type constrained callvirt).
                    if (op == 0x6f && !ins.constraint && !cargs.empty()) {
                        const SVal& recv = cargs[0];
                        if (!recv.truthy()) {
                            emit_throw(body, ins.il);
                            throw RaisedExc{{"System.NullReferenceException"}, body.image, body.fn.method->token, ins.il};
                        }
                        if (recv.kind == SKind::Ref) {
                            callee = dispatch_virtual_set(storage, recv.a, callee);
                        }
                    }
                    // Constrained IComparable<T>.CompareTo: for string, ldarga.s gave ByRef -> deref to string!
                    if (callee == B::CoreItemCompareTo && g.element == 14u &&
                        !cargs.empty() && cargs[0].kind == SKind::ByRef) {
                        cargs[0] = resolve_slot(cargs[0]);
                    }
                    SVal res = call_body(callee, std::move(cargs), body, ins);
                    if (g.bodies[callee].has_return) f.stack.push_back(res);
                    ++pc; break;
                }
                default:
                    throw StorageError{5, "unsupported opcode in SortedSet executor"};
                }
            } catch (const RaisedExc& ex) {
                if (!dispatch_exception(ex, pc)) throw;
            }
        }
        throw StorageError{3, "SortedSet IL fell off end of body"};
    }
};

}  // namespace sorted_set_exec
}  // namespace novaclr::vm::typed
