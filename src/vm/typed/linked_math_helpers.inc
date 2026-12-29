// Included by linked_list_add.cpp (no CMakeLists.txt changes).
#include "vm/typed/linked_math_helpers.h"

#include "interp/arithmetic.h"
#include "metadata/pe.h"
#include "metadata/signature.h"
#include "vm/typed/linked_scalar.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace novaclr::vm::typed {
namespace {

using MHBytes = std::vector<uint8_t>;

[[noreturn]] void mh_fail(int32_t status, uint32_t token, uint32_t il, const char* reason,
                          const Image* image = nullptr) {
    if (image) throw ir::Error{status, token, il, reason, image};
    throw metadata::ParseError{status, il, reason};
}

MHBytes mh_blob_slice(const Module& module, metadata::FileRange range) {
    metadata::ByteReader(module.image.bytes).require(range.offset, range.size, "invalid Math helper blob");
    const auto* ptr = module.image.bytes.data() + range.offset;
    return {ptr, ptr + range.size};
}

MHBytes mh_method_sig(const Module& module, const Method& method) {
    metadata::ByteReader(module.image.bytes).require(method.signature_offset, method.signature_size,
                                                     "invalid Math helper signature");
    const auto* ptr = module.image.bytes.data() + method.signature_offset;
    return {ptr, ptr + method.signature_size};
}

uint32_t mh_read_compressed(const MHBytes& data, size_t& pos) {
    if (pos >= data.size()) mh_fail(3, 0, 0, "truncated Math helper signature");
    const uint8_t b0 = data[pos++];
    if ((b0 & 0x80u) == 0u) return b0;
    if ((b0 & 0xc0u) == 0x80u) {
        if (pos >= data.size()) mh_fail(3, 0, 0, "truncated Math helper signature");
        return ((static_cast<uint32_t>(b0 & 0x3fu)) << 8u) | data[pos++];
    }
    if ((b0 & 0xe0u) == 0xc0u) {
        if (pos + 3u > data.size()) mh_fail(3, 0, 0, "truncated Math helper signature");
        const uint32_t v = ((static_cast<uint32_t>(b0 & 0x1fu)) << 24u) |
                           (static_cast<uint32_t>(data[pos]) << 16u) |
                           (static_cast<uint32_t>(data[pos + 1]) << 8u) |
                           static_cast<uint32_t>(data[pos + 2]);
        pos += 3u;
        return v;
    }
    mh_fail(3, 0, 0, "invalid compressed uint in Math helper signature");
}

uint32_t mh_decode_tdor(uint32_t coded) {
    const uint32_t rid = coded >> 2u;
    if (!rid || rid > 0xffffffu) return 0u;
    switch (coded & 3u) {
    case 0u: return 0x02000000u | rid;
    case 1u: return 0x01000000u | rid;
    case 2u: return 0x1b000000u | rid;
    default: return 0u;
    }
}

uint32_t mh_find_typedef(const Module& core, std::string_view ns, std::string_view name) {
    const auto& t = core.tables;
    uint32_t found = 0;
    for (uint32_t rid = 1; rid <= t.count(2); ++rid) {
        if (t.string(t.get(2, rid, 2)) == ns && t.string(t.get(2, rid, 1)) == name) {
            if (found) mh_fail(3, 0, 0, "duplicate CoreLib type definition");
            found = 0x02000000u | rid;
        }
    }
    return found;
}

uint32_t mh_find_nested_typedef(const Module& core, uint32_t enclosing, std::string_view name) {
    const auto& t = core.tables;
    uint32_t found = 0;
    for (uint32_t rid = 1; rid <= t.count(2); ++rid) {
        const uint32_t token = 0x02000000u | rid;
        const auto cls = core.classes.find(token);
        if (cls != core.classes.end() && cls->second.enclosing == enclosing &&
            t.string(t.get(2, rid, 1)) == name) {
            if (found) mh_fail(3, 0, 0, "duplicate CoreLib nested type");
            found = token;
        }
    }
    return found;
}

bool mh_check_param_flags(const Module& core, const Method& method,
                          std::initializer_list<uint16_t> expected) {
    const auto& t = core.tables;
    const uint32_t row = method.token & 0xffffffu;
    const uint32_t first = t.get(6, row, 5);
    const uint32_t end = row == t.count(6) ? t.count(8) + 1u : t.get(6, row + 1u, 5);
    if (method.parameter_count != expected.size() || !first || end < first || end > t.count(8) + 1u)
        return false;
    uint32_t seq = 1;
    uint32_t p = first;
    // Skip optional sequence 0 (return param metadata) if present.
    if (p < end && t.get(8, p, 1) == 0u) ++p;
    if (end - p != expected.size()) return false;
    for (uint16_t flags : expected) {
        if (t.get(8, p, 1) != seq || t.get(8, p, 0) != flags) return false;
        ++seq;
        ++p;
    }
    return true;
}

bool mh_check_valuetuple2_layout(const Module& core, uint32_t vt2_td,
                                 uint32_t& item1_field, uint32_t& item2_field) {
    const auto& t = core.tables;
    const uint32_t rid = vt2_td & 0xffffffu;
    if ((vt2_td >> 24) != 2u || !rid || rid > t.count(2)) return false;
    const auto cls = core.classes.find(vt2_td);
    if (cls == core.classes.end() || !cls->second.generic || cls->second.enclosing) return false;
    const uint32_t first = t.get(2, rid, 4);
    const uint32_t end = rid == t.count(2) ? t.count(4) + 1u : t.get(2, rid + 1u, 4);
    if (end < first || end - first != 2u) return false;
    for (uint8_t i = 0; i < 2u; ++i) {
        const uint32_t f = first + i;
        if (t.get(4, f, 0) != 6u) return false;
        if (t.string(t.get(4, f, 1)) != (i == 0u ? "Item1" : "Item2")) return false;
        const auto fblob = mh_blob_slice(core, t.blob(t.get(4, f, 2)));
        if (fblob != MHBytes{6u, 0x13u, i}) return false;
    }
    item1_field = 0x04000000u | first;
    item2_field = 0x04000000u | (first + 1u);
    return true;
}

bool mh_match_divrem_tuple_sig(const MHBytes& sig, uint32_t vt2_td, uint8_t element_tag) {
    if (sig.size() < 9u || sig[0] != 0u || sig[1] != 2u || sig[2] != 0x15u || sig[3] != 0x11u)
        return false;
    size_t pos = 4u;
    const uint32_t td = mh_decode_tdor(mh_read_compressed(sig, pos));
    if (td != vt2_td) return false;
    if (pos + 5u != sig.size()) return false;
    return sig[pos] == 2u && sig[pos + 1u] == element_tag && sig[pos + 2u] == element_tag &&
           sig[pos + 3u] == element_tag && sig[pos + 4u] == element_tag;
}

bool mh_match_vt2_typespec(const MHBytes& spec, uint32_t vt2_td, uint8_t& elem_tag, bool& open_generic) {
    if (spec.size() < 6u || spec[0] != 0x15u || spec[1] != 0x11u) return false;
    size_t pos = 2u;
    const uint32_t td = mh_decode_tdor(mh_read_compressed(spec, pos));
    if (td != vt2_td) return false;
    if (pos >= spec.size() || spec[pos++] != 2u) return false;
    if (pos + 4u == spec.size() && spec[pos] == 0x13u && spec[pos + 1u] == 0u &&
        spec[pos + 2u] == 0x13u && spec[pos + 3u] == 1u) {
        open_generic = true;
        elem_tag = 0u;
        return true;
    }
    if (pos + 2u == spec.size() && spec[pos] == spec[pos + 1u]) {
        const uint8_t tag = spec[pos];
        if ((tag >= 4u && tag <= 11u) || tag == 0x18u || tag == 0x19u) {
            open_generic = false;
            elem_tag = tag;
            return true;
        }
    }
    return false;
}

enum class MHSlot : uint8_t {
    Void,
    I32,
    I64,
    F32,
    F64,
    ByRefI32,
    ByRefI64,
    NativePtrI64,
    TupleRef,
    TupleVal,
};

MHSlot mh_slot_for_tag(uint8_t tag) {
    switch (tag) {
    case 1u: return MHSlot::Void;
    case 2u: case 3u: case 4u: case 5u: case 6u: case 7u: case 8u: case 9u:
        return MHSlot::I32;
    case 10u: case 11u:
        return MHSlot::I64;
    case 12u: return MHSlot::F32;
    case 13u: return MHSlot::F64;
    case 0x18u: case 0x19u:
        return sizeof(void*) == 8 ? MHSlot::I64 : MHSlot::I32;
    default:
        mh_fail(3, 0, 0, "unsupported Math helper element tag");
    }
}

bool mh_tag_is_wide(uint8_t tag) {
    return tag == 10u || tag == 11u || ((tag == 0x18u || tag == 0x19u) && sizeof(void*) == 8);
}

enum class MHService : uint8_t {
    None,
    Bmi2X64Supported,
    Bmi2X64MultiplyNoFlags,
    MathFmaDouble,
    MathFFmaSingle,
};

struct MHEdge {
    bool is_service = false;
    bool is_vt2_ctor = false;
    MHService service = MHService::None;
    uint32_t target_body = UINT32_MAX; // index into Program::bodies
    const Method* callee = nullptr;
    uint8_t vt2_elem_tag = 0; // for ValueTuple`2..ctor
    uint8_t field_index = 0;  // 1=Item1, 2=Item2 for stfld
};

struct MHBody {
    const Method* method = nullptr;
    std::vector<Instruction> code;
    std::vector<MHSlot> params;
    std::vector<MHSlot> locals;
    std::vector<uint8_t> local_tags;
    MHSlot result = MHSlot::Void;
    uint8_t element_tag = 0;
    bool is_internal_call = false;
    bool is_vt2_ctor = false;
    bool is_out_call = false;
    bool is_tuple_call = false;
    MHService internal_service = MHService::None;
    std::map<uint32_t, MHEdge> edges; // IL offset -> resolved call/newobj/stfld
};

struct MHVal {
    MHSlot kind = MHSlot::Void;
    uint64_t bits = 0;
    uint64_t second = 0; // for TupleVal
    uint32_t ref_id = 0; // 0=caller out arg, 1..N=local slot + 1
};

}  // namespace

struct LinkedMathHelpers::Program {
    const Image* image = nullptr;
    size_t total_bytes = 0;
    uint32_t vt2_td = 0;
    uint32_t vt2_ctor_body = UINT32_MAX;
    std::vector<MHBody> bodies;
    std::map<uint32_t, uint32_t> token_to_body;
};

namespace {

void mh_decode_locals(const Module& core, const Method& method,
                      std::vector<MHSlot>& locals, std::vector<uint8_t>& tags) {
    locals.clear();
    tags.clear();
    if (!method.local_signature) {
        if (method.local_count) mh_fail(3, method.token, 0, "local count without signature", &core.image);
        return;
    }
    const auto& t = core.tables;
    const uint32_t rid = method.local_signature & 0xffffffu;
    if ((method.local_signature >> 24) != 17u || !rid || rid > t.count(17))
        mh_fail(3, method.token, 0, "invalid Math helper local signature", &core.image);
    const auto range = t.blob(t.get(17, rid, 0));
    metadata::ByteReader(core.image.bytes).require(range.offset, range.size, "invalid local signature range");
    const auto nodes = metadata::decode_local_signature_tree(
        core.image.bytes.data() + range.offset, range.size, range.offset,
        {t.count(2), t.count(1), 0u, 0u});
    if (nodes.size() != method.local_count)
        mh_fail(3, method.token, 0, "mismatched Math helper local count", &core.image);
    for (const auto& node : nodes) {
        if (!node.children.empty())
            mh_fail(3, method.token, 0, "unsupported compound local in Math helper", &core.image);
        const uint8_t tag = static_cast<uint8_t>(node.kind);
        locals.push_back(mh_slot_for_tag(tag));
        tags.push_back(tag);
    }
}

void mh_validate_body(const Module& core, LinkedMathHelpers::Program& prog, MHBody& body,
                      uint32_t bmi2_x64_td, const Method* bmi2_supported, const Method* bmi2_mul_noflags,
                      const Method* fma_double, const Method* fma_single) {
    if (body.is_internal_call) {
        const auto& m = *body.method;
        if (m.impl_flags != 0x1000u || m.rva != 0u || m.il_size != 0u || m.body_size != 0u ||
            m.local_signature != 0u || m.has_sections) {
            mh_fail(3, m.token, 0, "tampered Math InternalCall metadata", &core.image);
        }
        return;
    }
    const auto& m = *body.method;
    if (m.has_sections || !m.il_size || m.il_size > 512u) {
        mh_fail(3, m.token, 0, "invalid Math helper IL body", &core.image);
    }
    mh_decode_locals(core, m, body.locals, body.local_tags);
    Function fn;
    fn.method = &m;
    fn.origin = &core.image;
    try {
        decode(core, fn);
    } catch (const metadata::ParseError& e) {
        const auto offset = e.offset >= m.il_offset && e.offset - m.il_offset < m.il_size
            ? static_cast<uint32_t>(e.offset - m.il_offset) : 0u;
        mh_fail(e.status, m.token, offset, e.reason, &core.image);
    }
    if (fn.code.empty()) mh_fail(3, m.token, 0, "empty Math helper IL", &core.image);
    body.code = std::move(fn.code);
    const auto& t = core.tables;

    // Resolve all call/newobj/stfld operands and reject any unknown opcodes or prefixes.
    for (const auto& ins : body.code) {
        if (ins.constraint || ins.tail || ins.is_volatile || ins.read_only || ins.alignment)
            mh_fail(3, m.token, ins.il, "unsupported prefix in Math helper IL", &core.image);
        const uint32_t op = ins.op;
        if (op == 0x28u) { // call
            if ((ins.operand >> 24) != 6u)
                mh_fail(3, m.token, ins.il, "non-MethodDef call in Math helper IL", &core.image);
            const uint32_t rid = ins.operand & 0xffffffu;
            if (!rid || rid > core.image.methods.size())
                mh_fail(3, m.token, ins.il, "invalid call token in Math helper IL", &core.image);
            const Method& callee = core.image.methods[rid - 1u];
            MHEdge edge{};
            edge.callee = &callee;
            const auto found = prog.token_to_body.find(callee.token);
            if (found != prog.token_to_body.end() && !prog.bodies[found->second].is_internal_call) {
                edge.target_body = found->second;
            } else if (bmi2_supported && callee.token == bmi2_supported->token) {
                edge.is_service = true;
                edge.service = MHService::Bmi2X64Supported;
            } else if (bmi2_mul_noflags && callee.token == bmi2_mul_noflags->token) {
                edge.is_service = true;
                edge.service = MHService::Bmi2X64MultiplyNoFlags;
            } else if (fma_double && callee.token == fma_double->token) {
                edge.is_service = true;
                edge.service = MHService::MathFmaDouble;
            } else if (fma_single && callee.token == fma_single->token) {
                edge.is_service = true;
                edge.service = MHService::MathFFmaSingle;
            } else {
                (void)bmi2_x64_td;
                mh_fail(3, m.token, ins.il, "unexpected call target in Math helper IL", &core.image);
            }
            body.edges.emplace(ins.il, edge);
        } else if (op == 0x73u) { // newobj ValueTuple`2..ctor
            if ((ins.operand >> 24) != 10u)
                mh_fail(3, m.token, ins.il, "invalid newobj token in Math helper IL", &core.image);
            const uint32_t rid = ins.operand & 0xffffffu;
            if (!rid || rid > t.count(10))
                mh_fail(3, m.token, ins.il, "out-of-range MemberRef in Math helper IL", &core.image);
            const uint32_t parent = t.get(10, rid, 0);
            if ((parent & 7u) != 4u || t.string(t.get(10, rid, 1)) != ".ctor")
                mh_fail(3, m.token, ins.il, "unexpected newobj target in Math helper IL", &core.image);
            const uint32_t ts_rid = parent >> 3u;
            if (!ts_rid || ts_rid > t.count(27))
                mh_fail(3, m.token, ins.il, "invalid TypeSpec in Math helper newobj", &core.image);
            const auto ts_blob = mh_blob_slice(core, t.blob(t.get(27, ts_rid, 0)));
            const auto mr_sig = mh_blob_slice(core, t.blob(t.get(10, rid, 2)));
            uint8_t elem_tag = 0;
            bool open = false;
            if (!mh_match_vt2_typespec(ts_blob, prog.vt2_td, elem_tag, open) || open ||
                mr_sig != MHBytes{0x20u, 2u, 1u, 0x13u, 0u, 0x13u, 1u}) {
                mh_fail(3, m.token, ins.il, "invalid ValueTuple`2 newobj in Math helper IL", &core.image);
            }
            MHEdge edge{};
            edge.is_vt2_ctor = true;
            edge.target_body = prog.vt2_ctor_body;
            edge.callee = prog.bodies[prog.vt2_ctor_body].method;
            edge.vt2_elem_tag = elem_tag;
            body.edges.emplace(ins.il, edge);
        } else if (op == 0x7du) { // stfld Item1 / Item2 inside ValueTuple`2..ctor
            if (!body.is_vt2_ctor || (ins.operand >> 24) != 10u)
                mh_fail(3, m.token, ins.il, "unexpected stfld in Math helper IL", &core.image);
            const uint32_t rid = ins.operand & 0xffffffu;
            if (!rid || rid > t.count(10))
                mh_fail(3, m.token, ins.il, "invalid MemberRef in ValueTuple`2 stfld", &core.image);
            const uint32_t parent = t.get(10, rid, 0);
            const auto fname = t.string(t.get(10, rid, 1));
            const uint8_t fidx = fname == "Item1" ? 1u : fname == "Item2" ? 2u : 0u;
            if ((parent & 7u) != 4u || !fidx)
                mh_fail(3, m.token, ins.il, "unexpected field in ValueTuple`2..ctor", &core.image);
            const uint32_t ts_rid = parent >> 3u;
            if (!ts_rid || ts_rid > t.count(27))
                mh_fail(3, m.token, ins.il, "invalid TypeSpec in ValueTuple`2 stfld", &core.image);
            const auto ts_blob = mh_blob_slice(core, t.blob(t.get(27, ts_rid, 0)));
            const auto f_sig = mh_blob_slice(core, t.blob(t.get(10, rid, 2)));
            uint8_t dummy_tag = 0;
            bool open = false;
            if (!mh_match_vt2_typespec(ts_blob, prog.vt2_td, dummy_tag, open) || !open ||
                f_sig != MHBytes{6u, 0x13u, static_cast<uint8_t>(fidx - 1u)}) {
                mh_fail(3, m.token, ins.il, "mismatched ValueTuple`2 field signature", &core.image);
            }
            MHEdge edge{};
            edge.field_index = fidx;
            body.edges.emplace(ins.il, edge);
        }
    }

    // Abstract stack-height & type verification across all reachable instructions + branch targets.
    const size_t n = body.code.size();
    std::vector<bool> visited(n, false);
    std::vector<std::vector<MHSlot>> state(n);
    std::vector<size_t> worklist;
    state[0] = {};
    visited[0] = true;
    worklist.push_back(0);

    const auto merge_edge = [&](size_t from_idx, size_t dst, const std::vector<MHSlot>& stack) {
        if (dst >= n)
            mh_fail(3, m.token, body.code[from_idx].il, "invalid branch target in Math helper IL", &core.image);
        if (!visited[dst]) {
            visited[dst] = true;
            state[dst] = stack;
            worklist.push_back(dst);
        } else if (state[dst] != stack) {
            mh_fail(3, m.token, body.code[from_idx].il, "inconsistent stack height/type in Math helper IL",
                    &core.image);
        }
    };

    const auto pop_slot = [&](std::vector<MHSlot>& st, uint32_t il) -> MHSlot {
        if (st.empty()) mh_fail(3, m.token, il, "evaluation stack underflow in Math helper IL", &core.image);
        const auto v = st.back();
        st.pop_back();
        return v;
    };

    while (!worklist.empty()) {
        const size_t idx = worklist.back();
        worklist.pop_back();
        const auto& ins = body.code[idx];
        auto st = state[idx];
        const uint32_t op = ins.op;
        bool falls_through = true;

        switch (op) {
        case 0x00u: break; // nop
        case 0x02u: case 0x03u: case 0x04u: case 0x05u: case 0x0eu: {
            const uint32_t arg = op == 0x0eu ? ins.operand : (op - 0x02u);
            if (arg >= body.params.size())
                mh_fail(3, m.token, ins.il, "arg index out of range in Math helper IL", &core.image);
            st.push_back(body.params[arg]);
            break;
        }
        case 0x06u: case 0x07u: case 0x08u: case 0x09u: case 0x11u: {
            const uint32_t loc = op == 0x11u ? ins.operand : (op - 0x06u);
            if (loc >= body.locals.size())
                mh_fail(3, m.token, ins.il, "local index out of range in Math helper IL", &core.image);
            st.push_back(body.locals[loc]);
            break;
        }
        case 0x12u: { // ldloca.s
            const uint32_t loc = ins.operand;
            if (loc >= body.locals.size())
                mh_fail(3, m.token, ins.il, "ldloca index out of range in Math helper IL", &core.image);
            if (body.locals[loc] == MHSlot::I64) st.push_back(MHSlot::ByRefI64);
            else if (body.locals[loc] == MHSlot::I32) st.push_back(MHSlot::ByRefI32);
            else mh_fail(3, m.token, ins.il, "unsupported ldloca type in Math helper IL", &core.image);
            break;
        }
        case 0x0au: case 0x0bu: case 0x0cu: case 0x0du: case 0x13u: {
            const uint32_t loc = op == 0x13u ? ins.operand : (op - 0x0au);
            if (loc >= body.locals.size())
                mh_fail(3, m.token, ins.il, "stloc index out of range in Math helper IL", &core.image);
            const auto v = pop_slot(st, ins.il);
            if (v != body.locals[loc])
                mh_fail(3, m.token, ins.il, "stloc type mismatch in Math helper IL", &core.image);
            break;
        }
        case 0x15u: case 0x16u: case 0x17u: case 0x18u: case 0x19u:
        case 0x1au: case 0x1bu: case 0x1cu: case 0x1du: case 0x1eu:
        case 0x1fu: case 0x20u:
            st.push_back(MHSlot::I32);
            break;
        case 0x21u:
            st.push_back(MHSlot::I64);
            break;
        case 0x25u: { // dup
            if (st.empty()) mh_fail(3, m.token, ins.il, "dup on empty stack", &core.image);
            st.push_back(st.back());
            break;
        }
        case 0x26u:
            (void)pop_slot(st, ins.il);
            break;
        case 0x2au: { // ret
            if (body.result == MHSlot::Void) {
                if (!st.empty()) mh_fail(3, m.token, ins.il, "non-empty stack at void ret", &core.image);
            } else {
                const auto v = pop_slot(st, ins.il);
                if (!st.empty() || v != body.result)
                    mh_fail(3, m.token, ins.il, "return type mismatch in Math helper IL", &core.image);
            }
            falls_through = false;
            break;
        }
        case 0x2bu: case 0x38u: { // br / br.s
            merge_edge(idx, ins.target, st);
            falls_through = false;
            break;
        }
        case 0x2cu: case 0x2du: case 0x39u: case 0x3au: { // brfalse / brtrue
            const auto c = pop_slot(st, ins.il);
            if (c != MHSlot::I32 && c != MHSlot::I64)
                mh_fail(3, m.token, ins.il, "invalid branch condition in Math helper IL", &core.image);
            merge_edge(idx, ins.target, st);
            break;
        }
        case 0x54u: { // stind.i4
            const auto v = pop_slot(st, ins.il);
            const auto a = pop_slot(st, ins.il);
            if (v != MHSlot::I32 || a != MHSlot::ByRefI32)
                mh_fail(3, m.token, ins.il, "invalid stind.i4 in Math helper IL", &core.image);
            break;
        }
        case 0x55u: { // stind.i8
            const auto v = pop_slot(st, ins.il);
            const auto a = pop_slot(st, ins.il);
            if (v != MHSlot::I64 || a != MHSlot::ByRefI64)
                mh_fail(3, m.token, ins.il, "invalid stind.i8 in Math helper IL", &core.image);
            break;
        }
        case 0x58u: case 0x59u: case 0x5au: case 0x5bu: case 0x5cu:
        case 0x5fu: case 0x60u: case 0x61u: {
            const auto b = pop_slot(st, ins.il);
            const auto a = pop_slot(st, ins.il);
            if (a != b || (a != MHSlot::I32 && a != MHSlot::I64))
                mh_fail(3, m.token, ins.il, "invalid binary op types in Math helper IL", &core.image);
            st.push_back(a);
            break;
        }
        case 0x62u: case 0x63u: case 0x64u: { // shl, shr, shr.un
            const auto s = pop_slot(st, ins.il);
            const auto a = pop_slot(st, ins.il);
            if (s != MHSlot::I32 || (a != MHSlot::I32 && a != MHSlot::I64))
                mh_fail(3, m.token, ins.il, "invalid shift types in Math helper IL", &core.image);
            st.push_back(a);
            break;
        }
        case 0x67u: case 0x68u: case 0x69u: case 0x6du: case 0xd1u: case 0xd2u: {
            const auto a = pop_slot(st, ins.il);
            if (a != MHSlot::I32 && a != MHSlot::I64)
                mh_fail(3, m.token, ins.il, "invalid 32-bit conv operand in Math helper IL", &core.image);
            st.push_back(MHSlot::I32);
            break;
        }
        case 0x6au: case 0x6eu: { // conv.i8, conv.u8
            const auto a = pop_slot(st, ins.il);
            if (a != MHSlot::I32 && a != MHSlot::I64)
                mh_fail(3, m.token, ins.il, "invalid 64-bit conv operand in Math helper IL", &core.image);
            st.push_back(MHSlot::I64);
            break;
        }
        case 0xe0u: { // conv.u (used in dead Bmi2 branch: ldloca.s 0 -> ulong*)
            const auto a = pop_slot(st, ins.il);
            if (a == MHSlot::ByRefI64) st.push_back(MHSlot::NativePtrI64);
            else if (a == MHSlot::I32 || a == MHSlot::I64)
                st.push_back(sizeof(void*) == 8 ? MHSlot::I64 : MHSlot::I32);
            else mh_fail(3, m.token, ins.il, "invalid conv.u operand in Math helper IL", &core.image);
            break;
        }
        case 0x28u: { // call
            const auto& edge = body.edges.at(ins.il);
            if (edge.is_service) {
                switch (edge.service) {
                case MHService::Bmi2X64Supported:
                    st.push_back(MHSlot::I32);
                    break;
                case MHService::Bmi2X64MultiplyNoFlags: {
                    const auto p = pop_slot(st, ins.il);
                    const auto b = pop_slot(st, ins.il);
                    const auto a = pop_slot(st, ins.il);
                    if (a != MHSlot::I64 || b != MHSlot::I64 || p != MHSlot::NativePtrI64)
                        mh_fail(3, m.token, ins.il, "invalid MultiplyNoFlags call args", &core.image);
                    st.push_back(MHSlot::I64);
                    break;
                }
                case MHService::MathFmaDouble: {
                    const auto c = pop_slot(st, ins.il);
                    const auto b = pop_slot(st, ins.il);
                    const auto a = pop_slot(st, ins.il);
                    if (a != MHSlot::F64 || b != MHSlot::F64 || c != MHSlot::F64)
                        mh_fail(3, m.token, ins.il, "invalid Math.FusedMultiplyAdd args", &core.image);
                    st.push_back(MHSlot::F64);
                    break;
                }
                case MHService::MathFFmaSingle: {
                    const auto c = pop_slot(st, ins.il);
                    const auto b = pop_slot(st, ins.il);
                    const auto a = pop_slot(st, ins.il);
                    if (a != MHSlot::F32 || b != MHSlot::F32 || c != MHSlot::F32)
                        mh_fail(3, m.token, ins.il, "invalid MathF.FusedMultiplyAdd args", &core.image);
                    st.push_back(MHSlot::F32);
                    break;
                }
                default:
                    mh_fail(3, m.token, ins.il, "unknown Math helper service", &core.image);
                }
            } else {
                const auto& callee = prog.bodies[edge.target_body];
                if (st.size() < callee.params.size())
                    mh_fail(3, m.token, ins.il, "stack underflow at Math helper call", &core.image);
                for (size_t i = callee.params.size(); i > 0; --i) {
                    const auto actual = pop_slot(st, ins.il);
                    if (actual != callee.params[i - 1u])
                        mh_fail(3, m.token, ins.il, "argument mismatch at Math helper call", &core.image);
                }
                if (callee.result != MHSlot::Void) st.push_back(callee.result);
            }
            break;
        }
        case 0x73u: { // newobj ValueTuple`2..ctor
            const auto& edge = body.edges.at(ins.il);
            const auto expected = mh_slot_for_tag(edge.vt2_elem_tag);
            const auto b = pop_slot(st, ins.il);
            const auto a = pop_slot(st, ins.il);
            if (a != expected || b != expected)
                mh_fail(3, m.token, ins.il, "ValueTuple`2 newobj argument mismatch", &core.image);
            st.push_back(MHSlot::TupleVal);
            break;
        }
        case 0x7du: { // stfld inside ValueTuple`2..ctor
            const auto v = pop_slot(st, ins.il);
            const auto obj = pop_slot(st, ins.il);
            if (obj != MHSlot::TupleRef || (v != MHSlot::I32 && v != MHSlot::I64))
                mh_fail(3, m.token, ins.il, "invalid stfld in ValueTuple`2..ctor", &core.image);
            break;
        }
        default:
            mh_fail(3, m.token, ins.il, "unsupported opcode in Math helper IL", &core.image);
        }

        if (st.size() > 16u) mh_fail(3, m.token, ins.il, "stack depth limit in Math helper IL", &core.image);
        if (falls_through) {
            if (idx + 1u >= n) mh_fail(3, m.token, ins.il, "fall-off end of Math helper IL", &core.image);
            merge_edge(idx, idx + 1u, st);
        }
    }

    // Ensure no unreachable bytes hide tampered opcodes: validate every decoded instruction was visited.
    for (size_t i = 0; i < n; ++i) {
        if (!visited[i]) mh_fail(3, m.token, body.code[i].il, "unreachable instruction in Math helper IL", &core.image);
    }
}

void mh_emit_trace(const LinkedManifest::Trace& trace, const Method& caller, const Instruction& ins,
                   const Method& callee, const char* event) {
    if (trace) trace(caller, ins, callee, event);
}

MHVal mh_exec_body(const LinkedMathHelpers::Program& prog, uint32_t body_idx,
                   const MHVal* args, size_t arg_count,
                   uint64_t& caller_out_val, bool& caller_wrote_out,
                   uint64_t& tuple_item1, uint64_t& tuple_item2,
                   uint64_t& budget, uint32_t depth,
                   const LinkedManifest::Trace& trace) {
    if (!depth) mh_fail(7, prog.bodies[body_idx].method->token, 0, "Math helper call depth limit", prog.image);
    const auto& body = prog.bodies[body_idx];
    if (arg_count != body.params.size())
        mh_fail(3, body.method->token, 0, "Math helper arity mismatch", prog.image);

    std::vector<uint64_t> locals(body.locals.size(), 0u);
    std::array<MHVal, 16> stack{};
    size_t sp = 0;
    size_t pc = 0;

    const auto push = [&](MHVal v, uint32_t il) {
        if (sp >= stack.size()) mh_fail(3, body.method->token, il, "Math helper stack overflow", prog.image);
        stack[sp++] = v;
    };
    const auto pop = [&](uint32_t il) -> MHVal {
        if (!sp) mh_fail(3, body.method->token, il, "Math helper stack underflow", prog.image);
        return stack[--sp];
    };

    const auto throw_core = [&](const Instruction& ins, const char* ex_name) -> void {
        Instruction fault_ins = ins;
        fault_ins.operand = 0u;
        mh_emit_trace(trace, *body.method, fault_ins, *body.method, "throw");
        mh_fail(6, body.method->token, ins.il, ex_name, prog.image);
    };

    while (pc < body.code.size()) {
        if (!budget) mh_fail(7, body.method->token, body.code[pc].il, "Math helper step budget", prog.image);
        --budget;
        const auto& ins = body.code[pc];
        const uint32_t op = ins.op;
        size_t next_pc = pc + 1u;

        switch (op) {
        case 0x00u: break;
        case 0x02u: case 0x03u: case 0x04u: case 0x05u: case 0x0eu: {
            const uint32_t idx = op == 0x0eu ? ins.operand : (op - 0x02u);
            push(args[idx], ins.il);
            break;
        }
        case 0x06u: case 0x07u: case 0x08u: case 0x09u: case 0x11u: {
            const uint32_t idx = op == 0x11u ? ins.operand : (op - 0x06u);
            push({body.locals[idx], locals[idx], 0u, 0u}, ins.il);
            break;
        }
        case 0x12u: { // ldloca.s
            const uint32_t idx = ins.operand;
            const auto ref_kind = body.locals[idx] == MHSlot::I64 ? MHSlot::ByRefI64 : MHSlot::ByRefI32;
            push({ref_kind, 0u, 0u, idx + 1u}, ins.il);
            break;
        }
        case 0x0au: case 0x0bu: case 0x0cu: case 0x0du: case 0x13u: {
            const uint32_t idx = op == 0x13u ? ins.operand : (op - 0x0au);
            const auto v = pop(ins.il);
            locals[idx] = body.locals[idx] == MHSlot::I32 ? static_cast<uint32_t>(v.bits) : v.bits;
            break;
        }
        case 0x15u: case 0x16u: case 0x17u: case 0x18u: case 0x19u:
        case 0x1au: case 0x1bu: case 0x1cu: case 0x1du: case 0x1eu: {
            const int32_t val = static_cast<int32_t>(op) - 0x16;
            push({MHSlot::I32, static_cast<uint32_t>(val), 0u, 0u}, ins.il);
            break;
        }
        case 0x1fu: case 0x20u:
            push({MHSlot::I32, ins.operand, 0u, 0u}, ins.il);
            break;
        case 0x21u:
            push({MHSlot::I64, ins.wide, 0u, 0u}, ins.il);
            break;
        case 0x25u: {
            if (!sp) mh_fail(3, body.method->token, ins.il, "dup underflow", prog.image);
            push(stack[sp - 1u], ins.il);
            break;
        }
        case 0x26u:
            (void)pop(ins.il);
            break;
        case 0x2au:
            return body.result == MHSlot::Void ? MHVal{} : pop(ins.il);
        case 0x2bu: case 0x38u:
            next_pc = ins.target;
            break;
        case 0x2cu: case 0x39u: {
            const auto c = pop(ins.il);
            const bool zero = c.kind == MHSlot::I32 ? (static_cast<uint32_t>(c.bits) == 0u) : (c.bits == 0u);
            if (zero) next_pc = ins.target;
            break;
        }
        case 0x2du: case 0x3au: {
            const auto c = pop(ins.il);
            const bool nonzero = c.kind == MHSlot::I32 ? (static_cast<uint32_t>(c.bits) != 0u) : (c.bits != 0u);
            if (nonzero) next_pc = ins.target;
            break;
        }
        case 0x54u: { // stind.i4
            const auto v = pop(ins.il);
            const auto a = pop(ins.il);
            const uint32_t w = static_cast<uint32_t>(v.bits);
            if (a.ref_id == 0u) {
                caller_out_val = w;
                caller_wrote_out = true;
            } else {
                locals.at(a.ref_id - 1u) = w;
            }
            break;
        }
        case 0x55u: { // stind.i8
            const auto v = pop(ins.il);
            const auto a = pop(ins.il);
            if (a.ref_id == 0u) {
                caller_out_val = v.bits;
                caller_wrote_out = true;
            } else {
                locals.at(a.ref_id - 1u) = v.bits;
            }
            break;
        }
        case 0x58u: { // add
            const auto b = pop(ins.il);
            const auto a = pop(ins.il);
            const uint64_t r = a.kind == MHSlot::I32
                ? static_cast<uint32_t>(static_cast<uint32_t>(a.bits) + static_cast<uint32_t>(b.bits))
                : (a.bits + b.bits);
            push({a.kind, r, 0u, 0u}, ins.il);
            break;
        }
        case 0x59u: { // sub
            const auto b = pop(ins.il);
            const auto a = pop(ins.il);
            const uint64_t r = a.kind == MHSlot::I32
                ? static_cast<uint32_t>(static_cast<uint32_t>(a.bits) - static_cast<uint32_t>(b.bits))
                : (a.bits - b.bits);
            push({a.kind, r, 0u, 0u}, ins.il);
            break;
        }
        case 0x5au: { // mul
            const auto b = pop(ins.il);
            const auto a = pop(ins.il);
            const uint64_t r = a.kind == MHSlot::I32
                ? static_cast<uint32_t>(static_cast<uint32_t>(a.bits) * static_cast<uint32_t>(b.bits))
                : (a.bits * b.bits);
            push({a.kind, r, 0u, 0u}, ins.il);
            break;
        }
        case 0x5bu: { // div (signed)
            const auto b = pop(ins.il);
            const auto a = pop(ins.il);
            if (a.kind == MHSlot::I32) {
                const uint32_t ua = static_cast<uint32_t>(a.bits);
                const uint32_t ub = static_cast<uint32_t>(b.bits);
                if (ub == 0u) throw_core(ins, "System.DivideByZeroException");
                if (ua == 0x80000000u && ub == 0xffffffffu) throw_core(ins, "System.OverflowException");
                const int32_t sa = interp::signed_bits(ua);
                const int32_t sb = interp::signed_bits(ub);
                push({MHSlot::I32, static_cast<uint32_t>(sa / sb), 0u, 0u}, ins.il);
            } else {
                const uint64_t ua = a.bits;
                const uint64_t ub = b.bits;
                if (ub == 0u) throw_core(ins, "System.DivideByZeroException");
                if (ua == (uint64_t{1} << 63u) && ub == UINT64_MAX) throw_core(ins, "System.OverflowException");
                int64_t sa = 0, sb = 0;
                std::memcpy(&sa, &ua, sizeof(sa));
                std::memcpy(&sb, &ub, sizeof(sb));
                const int64_t q = sa / sb;
                uint64_t uq = 0;
                std::memcpy(&uq, &q, sizeof(uq));
                push({MHSlot::I64, uq, 0u, 0u}, ins.il);
            }
            break;
        }
        case 0x5cu: { // div.un
            const auto b = pop(ins.il);
            const auto a = pop(ins.il);
            if (a.kind == MHSlot::I32) {
                const uint32_t ua = static_cast<uint32_t>(a.bits);
                const uint32_t ub = static_cast<uint32_t>(b.bits);
                if (ub == 0u) throw_core(ins, "System.DivideByZeroException");
                push({MHSlot::I32, ua / ub, 0u, 0u}, ins.il);
            } else {
                if (b.bits == 0u) throw_core(ins, "System.DivideByZeroException");
                push({MHSlot::I64, a.bits / b.bits, 0u, 0u}, ins.il);
            }
            break;
        }
        case 0x5fu: { // and
            const auto b = pop(ins.il);
            const auto a = pop(ins.il);
            const uint64_t r = a.kind == MHSlot::I32
                ? (static_cast<uint32_t>(a.bits) & static_cast<uint32_t>(b.bits))
                : (a.bits & b.bits);
            push({a.kind, r, 0u, 0u}, ins.il);
            break;
        }
        case 0x60u: { // or
            const auto b = pop(ins.il);
            const auto a = pop(ins.il);
            const uint64_t r = a.kind == MHSlot::I32
                ? (static_cast<uint32_t>(a.bits) | static_cast<uint32_t>(b.bits))
                : (a.bits | b.bits);
            push({a.kind, r, 0u, 0u}, ins.il);
            break;
        }
        case 0x61u: { // xor
            const auto b = pop(ins.il);
            const auto a = pop(ins.il);
            const uint64_t r = a.kind == MHSlot::I32
                ? (static_cast<uint32_t>(a.bits) ^ static_cast<uint32_t>(b.bits))
                : (a.bits ^ b.bits);
            push({a.kind, r, 0u, 0u}, ins.il);
            break;
        }
        case 0x62u: { // shl
            const auto s = pop(ins.il);
            const auto a = pop(ins.il);
            if (a.kind == MHSlot::I32) {
                const uint32_t sh = static_cast<uint32_t>(s.bits) & 31u;
                push({MHSlot::I32, static_cast<uint32_t>(static_cast<uint32_t>(a.bits) << sh), 0u, 0u}, ins.il);
            } else {
                const uint32_t sh = static_cast<uint32_t>(s.bits) & 63u;
                push({MHSlot::I64, a.bits << sh, 0u, 0u}, ins.il);
            }
            break;
        }
        case 0x63u: { // shr (arithmetic)
            const auto s = pop(ins.il);
            const auto a = pop(ins.il);
            if (a.kind == MHSlot::I32) {
                const uint32_t ua = static_cast<uint32_t>(a.bits);
                const uint32_t sh = static_cast<uint32_t>(s.bits) & 31u;
                const uint32_t sign = (ua & 0x80000000u) && sh ? (~uint32_t{0} << (32u - sh)) : 0u;
                push({MHSlot::I32, (ua >> sh) | sign, 0u, 0u}, ins.il);
            } else {
                const uint32_t sh = static_cast<uint32_t>(s.bits) & 63u;
                const uint64_t sign = (a.bits & (uint64_t{1} << 63u)) && sh ? (~uint64_t{0} << (64u - sh)) : 0u;
                push({MHSlot::I64, (a.bits >> sh) | sign, 0u, 0u}, ins.il);
            }
            break;
        }
        case 0x64u: { // shr.un (logical)
            const auto s = pop(ins.il);
            const auto a = pop(ins.il);
            if (a.kind == MHSlot::I32) {
                const uint32_t sh = static_cast<uint32_t>(s.bits) & 31u;
                push({MHSlot::I32, static_cast<uint32_t>(a.bits) >> sh, 0u, 0u}, ins.il);
            } else {
                const uint32_t sh = static_cast<uint32_t>(s.bits) & 63u;
                push({MHSlot::I64, a.bits >> sh, 0u, 0u}, ins.il);
            }
            break;
        }
        case 0x67u: { // conv.i1 (sign-extend low 8 bits to I32)
            const auto a = pop(ins.il);
            const uint32_t lo = static_cast<uint32_t>(a.bits) & 0xffu;
            const uint32_t sx = (lo ^ 0x80u) - 0x80u;
            push({MHSlot::I32, sx, 0u, 0u}, ins.il);
            break;
        }
        case 0x68u: { // conv.i2 (sign-extend low 16 bits to I32)
            const auto a = pop(ins.il);
            const uint32_t lo = static_cast<uint32_t>(a.bits) & 0xffffu;
            const uint32_t sx = (lo ^ 0x8000u) - 0x8000u;
            push({MHSlot::I32, sx, 0u, 0u}, ins.il);
            break;
        }
        case 0x69u:
        case 0x6du: { // conv.i4 / conv.u4
            const auto a = pop(ins.il);
            push({MHSlot::I32, static_cast<uint32_t>(a.bits), 0u, 0u}, ins.il);
            break;
        }
        case 0x6au: { // conv.i8 (sign-extend I32 to I64)
            const auto a = pop(ins.il);
            uint64_t r = a.bits;
            if (a.kind == MHSlot::I32) {
                const int64_t sx = static_cast<int64_t>(interp::signed_bits(static_cast<uint32_t>(a.bits)));
                std::memcpy(&r, &sx, sizeof(r));
            }
            push({MHSlot::I64, r, 0u, 0u}, ins.il);
            break;
        }
        case 0x6eu: { // conv.u8 (zero-extend I32 to I64)
            const auto a = pop(ins.il);
            const uint64_t r = a.kind == MHSlot::I32 ? uint64_t{static_cast<uint32_t>(a.bits)} : a.bits;
            push({MHSlot::I64, r, 0u, 0u}, ins.il);
            break;
        }
        case 0xd1u: { // conv.u2
            const auto a = pop(ins.il);
            push({MHSlot::I32, static_cast<uint32_t>(a.bits) & 0xffffu, 0u, 0u}, ins.il);
            break;
        }
        case 0xd2u: { // conv.u1
            const auto a = pop(ins.il);
            push({MHSlot::I32, static_cast<uint32_t>(a.bits) & 0xffu, 0u, 0u}, ins.il);
            break;
        }
        case 0xe0u: { // conv.u
            const auto a = pop(ins.il);
            if (a.kind == MHSlot::ByRefI64) {
                push({MHSlot::NativePtrI64, 0u, 0u, a.ref_id}, ins.il);
            } else {
                const uint64_t r = a.kind == MHSlot::I32 ? uint64_t{static_cast<uint32_t>(a.bits)} : a.bits;
                push({sizeof(void*) == 8 ? MHSlot::I64 : MHSlot::I32, r, 0u, 0u}, ins.il);
            }
            break;
        }
        case 0x28u: { // call
            const auto& edge = body.edges.at(ins.il);
            if (edge.is_service) {
                mh_emit_trace(trace, *body.method, ins, *edge.callee, "service");
                switch (edge.service) {
                case MHService::Bmi2X64Supported:
                    push({MHSlot::I32, 0u, 0u, 0u}, ins.il);
                    break;
                case MHService::MathFmaDouble: {
                    const auto vc = pop(ins.il);
                    const auto vb = pop(ins.il);
                    const auto va = pop(ins.il);
                    double a = 0, b = 0, c = 0;
                    std::memcpy(&a, &va.bits, sizeof(a));
                    std::memcpy(&b, &vb.bits, sizeof(b));
                    std::memcpy(&c, &vc.bits, sizeof(c));
                    const double r = std::fma(a, b, c);
                    uint64_t rb = 0;
                    std::memcpy(&rb, &r, sizeof(rb));
                    push({MHSlot::F64, rb, 0u, 0u}, ins.il);
                    break;
                }
                case MHService::MathFFmaSingle: {
                    const auto vc = pop(ins.il);
                    const auto vb = pop(ins.il);
                    const auto va = pop(ins.il);
                    const uint32_t ua = static_cast<uint32_t>(va.bits);
                    const uint32_t ub = static_cast<uint32_t>(vb.bits);
                    const uint32_t uc = static_cast<uint32_t>(vc.bits);
                    float a = 0, b = 0, c = 0;
                    std::memcpy(&a, &ua, sizeof(a));
                    std::memcpy(&b, &ub, sizeof(b));
                    std::memcpy(&c, &uc, sizeof(c));
                    const float r = std::fmaf(a, b, c);
                    uint32_t rb = 0;
                    std::memcpy(&rb, &r, sizeof(rb));
                    push({MHSlot::F32, rb, 0u, 0u}, ins.il);
                    break;
                }
                default:
                    mh_fail(3, body.method->token, ins.il, "unreachable hardware intrinsic in Math helper",
                            prog.image);
                }
            } else {
                const auto& callee = prog.bodies[edge.target_body];
                std::array<MHVal, 4> cargs{};
                const size_t nparams = callee.params.size();
                for (size_t i = nparams; i > 0; --i) cargs[i - 1u] = pop(ins.il);
                // If an argument is a ByRef to one of our own locals (ref_id > 0), bind child's caller_out_val to it!
                uint32_t local_out_target = UINT32_MAX;
                uint64_t sub_out = 0;
                bool sub_wrote = false;
                for (size_t i = 0; i < nparams; ++i) {
                    if (cargs[i].kind == MHSlot::ByRefI32 || cargs[i].kind == MHSlot::ByRefI64) {
                        if (cargs[i].ref_id > 0u) {
                            local_out_target = cargs[i].ref_id - 1u;
                            cargs[i].ref_id = 0u;
                        }
                    }
                }
                mh_emit_trace(trace, *body.method, ins, *callee.method, "enter");
                MHVal ret{};
                try {
                    uint64_t sub_t1 = 0, sub_t2 = 0;
                    uint64_t& target_out = local_out_target != UINT32_MAX ? sub_out : caller_out_val;
                    bool& target_wrote = local_out_target != UINT32_MAX ? sub_wrote : caller_wrote_out;
                    ret = mh_exec_body(prog, edge.target_body, cargs.data(), nparams,
                                       target_out, target_wrote, sub_t1, sub_t2,
                                       budget, depth - 1u, trace);
                } catch (...) {
                    mh_emit_trace(trace, *body.method, ins, *callee.method, "unwind");
                    throw;
                }
                mh_emit_trace(trace, *body.method, ins, *callee.method, "return");
                if (local_out_target != UINT32_MAX && sub_wrote) {
                    locals.at(local_out_target) = sub_out;
                }
                if (callee.result != MHSlot::Void) push(ret, ins.il);
            }
            break;
        }
        case 0x73u: { // newobj ValueTuple`2..ctor
            const auto& edge = body.edges.at(ins.il);
            const auto item2 = pop(ins.il);
            const auto item1 = pop(ins.il);
            std::array<MHVal, 3> cargs{};
            cargs[0] = {MHSlot::TupleRef, 0u, 0u, 0u};
            cargs[1] = item1;
            cargs[2] = item2;
            uint64_t t1 = 0, t2 = 0;
            uint64_t dummy_out = 0;
            bool dummy_wrote = false;
            mh_emit_trace(trace, *body.method, ins, *edge.callee, "enter");
            try {
                (void)mh_exec_body(prog, edge.target_body, cargs.data(), 3u,
                                   dummy_out, dummy_wrote, t1, t2,
                                   budget, depth - 1u, trace);
            } catch (...) {
                mh_emit_trace(trace, *body.method, ins, *edge.callee, "unwind");
                throw;
            }
            mh_emit_trace(trace, *body.method, ins, *edge.callee, "return");
            push({MHSlot::TupleVal, t1, t2, 0u}, ins.il);
            break;
        }
        case 0x7du: { // stfld Item1 / Item2 inside ValueTuple`2..ctor
            const auto& edge = body.edges.at(ins.il);
            const auto val = pop(ins.il);
            (void)pop(ins.il); // TupleRef this
            const uint64_t stored = val.kind == MHSlot::I32 ? static_cast<uint32_t>(val.bits) : val.bits;
            if (edge.field_index == 1u) tuple_item1 = stored;
            else if (edge.field_index == 2u) tuple_item2 = stored;
            else mh_fail(3, body.method->token, ins.il, "invalid ValueTuple`2 field", prog.image);
            break;
        }
        default:
            mh_fail(3, body.method->token, ins.il, "unexpected opcode during Math helper execution", prog.image);
        }
        pc = next_pc;
    }
    mh_fail(3, body.method->token, 0, "Math helper fell off end of IL", prog.image);
}

}  // namespace

bool LinkedMathHelpers::candidate(const Call& call) noexcept {
    if (call.builtin == Builtin::NativeDivRem) return true;
    if (call.builtin != Builtin::MathScalar) return false;
    const uint8_t tag = static_cast<uint8_t>(call.id & 0xffu);
    const uint32_t op = call.id >> 8u;
    if (op == 0x28u) { // Op::DivRem
        return (tag >= 4u && tag <= 11u) || tag == 0x18u || tag == 0x19u;
    }
    if (op == 0x29u) { // Op::BigMulOut (long, long, out long)
        return tag == 10u;
    }
    if (op == 0x1Au) { // Op::FusedMultiplyAdd (float / double)
        return tag == 12u || tag == 13u;
    }
    return false;
}

std::shared_ptr<const LinkedMathHelpers::Program> LinkedMathHelpers::compile_program(const Module& core) {
    if (!linked_core_module(core))
        mh_fail(5, 0, 0, "Math helpers require authentic System.Private.CoreLib");

    auto prog = std::make_shared<Program>();
    prog->image = &core.image;

    const uint32_t math_td = mh_find_typedef(core, "System", "Math");
    const uint32_t mathf_td = mh_find_typedef(core, "System", "MathF");
    const uint32_t vt2_td = mh_find_typedef(core, "System", "ValueTuple`2");
    const uint32_t bmi2_td = mh_find_typedef(core, "System.Runtime.Intrinsics.X86", "Bmi2");
    const uint32_t bmi2_x64_td = bmi2_td ? mh_find_nested_typedef(core, bmi2_td, "X64") : 0u;
    if (!math_td || !mathf_td || !vt2_td || !bmi2_x64_td)
        mh_fail(5, 0, 0, "missing CoreLib Math/MathF/ValueTuple`2/Bmi2.X64 definitions");

    uint32_t vt2_f1 = 0, vt2_f2 = 0;
    if (!mh_check_valuetuple2_layout(core, vt2_td, vt2_f1, vt2_f2))
        mh_fail(3, vt2_td, 0, "invalid CoreLib ValueTuple`2 layout");
    prog->vt2_td = vt2_td;

    struct PrimSpec {
        std::string_view name;
        uint8_t tag;
        uint32_t td;
    };
    std::array<PrimSpec, 10> prim_ints = {{
        {"SByte", 4u, 0u}, {"Byte", 5u, 0u}, {"Int16", 6u, 0u}, {"UInt16", 7u, 0u},
        {"Int32", 8u, 0u}, {"UInt32", 9u, 0u}, {"Int64", 10u, 0u}, {"UInt64", 11u, 0u},
        {"IntPtr", 0x18u, 0u}, {"UIntPtr", 0x19u, 0u},
    }};
    for (auto& spec : prim_ints) {
        spec.td = mh_find_typedef(core, "System", spec.name);
        if (!spec.td) mh_fail(5, 0, 0, "missing CoreLib integer type for DivRem");
    }
    const uint32_t single_td = mh_find_typedef(core, "System", "Single");
    const uint32_t double_td = mh_find_typedef(core, "System", "Double");
    if (!single_td || !double_td) mh_fail(5, 0, 0, "missing CoreLib Single/Double definitions");

    const auto method_range = [&](uint32_t td) -> std::pair<uint32_t, uint32_t> {
        const auto& t = core.tables;
        const uint32_t rid = td & 0xffffffu;
        const uint32_t first = t.get(2, rid, 5);
        const uint32_t end = rid == t.count(2) ? t.count(6) + 1u : t.get(2, rid + 1u, 5);
        return {first, end};
    };

    const auto add_body = [&](const Method& m, MHBody body) -> uint32_t {
        body.method = &m;
        const uint32_t idx = static_cast<uint32_t>(prog->bodies.size());
        if (!prog->token_to_body.emplace(m.token, idx).second)
            mh_fail(3, m.token, 0, "duplicate CoreLib Math helper MethodDef");
        prog->total_bytes += m.il_size;
        prog->bodies.push_back(std::move(body));
        return idx;
    };

    // 1. Bind ValueTuple`2..ctor
    {
        const auto [first, end] = method_range(vt2_td);
        for (uint32_t mrid = first; mrid < end; ++mrid) {
            const Method& m = core.image.methods[mrid - 1u];
            if (m.name != ".ctor") continue;
            if (m.flags != 0x1886u || m.impl_flags != 0u || m.calling_convention != 0x20u ||
                mh_method_sig(core, m) != MHBytes{0x20u, 2u, 1u, 0x13u, 0u, 0x13u, 1u}) continue;
            MHBody b{};
            b.is_vt2_ctor = true;
            // Generic ValueTuple`2..ctor: params verified using placeholder I64 (or I32/I64 checked per call).
            b.params = {MHSlot::TupleRef, MHSlot::I64, MHSlot::I64};
            b.result = MHSlot::Void;
            prog->vt2_ctor_body = add_body(m, std::move(b));
            break;
        }
        if (prog->vt2_ctor_body == UINT32_MAX)
            mh_fail(5, vt2_td, 0, "missing CoreLib ValueTuple`2..ctor");
    }

    // 2. Locate Bmi2.X64 leaf capability probe & hardware intrinsic (for Math.BigMul validation)
    const Method* bmi2_supported = nullptr;
    const Method* bmi2_mul_noflags = nullptr;
    {
        const auto [first, end] = method_range(bmi2_x64_td);
        for (uint32_t mrid = first; mrid < end; ++mrid) {
            const Method& m = core.image.methods[mrid - 1u];
            const auto sig = mh_method_sig(core, m);
            if (m.name == "get_IsSupported" && sig == MHBytes{0u, 0u, 2u}) bmi2_supported = &m;
            if (m.name == "MultiplyNoFlags" && sig == MHBytes{0u, 3u, 11u, 11u, 11u, 0x0fu, 11u})
                bmi2_mul_noflags = &m;
        }
        if (!bmi2_supported || !bmi2_mul_noflags)
            mh_fail(5, bmi2_x64_td, 0, "missing CoreLib Bmi2.X64 methods");
    }

    // 3. Bind System.Math methods (DivRem out x2, DivRem tuple x10, BigMul out signed/unsigned + SoftwareFallback, FusedMultiplyAdd IC)
    const Method* fma_double = nullptr;
    {
        const auto [first, end] = method_range(math_td);
        for (uint32_t mrid = first; mrid < end; ++mrid) {
            const Method& m = core.image.methods[mrid - 1u];
            const auto sig = mh_method_sig(core, m);
            if (m.name == "FusedMultiplyAdd" && sig == MHBytes{0u, 3u, 13u, 13u, 13u, 13u}) {
                MHBody b{};
                b.params = {MHSlot::F64, MHSlot::F64, MHSlot::F64};
                b.result = MHSlot::F64;
                b.element_tag = 13u;
                b.is_internal_call = true;
                b.internal_service = MHService::MathFmaDouble;
                fma_double = &m;
                add_body(m, std::move(b));
                continue;
            }
            if (m.name == "DivRem") {
                if (sig == MHBytes{0u, 3u, 8u, 8u, 8u, 0x10u, 8u}) {
                    if (!mh_check_param_flags(core, m, {0u, 0u, 2u}))
                        mh_fail(3, m.token, 0, "invalid Math.DivRem(int,int,out int) params");
                    MHBody b{};
                    b.params = {MHSlot::I32, MHSlot::I32, MHSlot::ByRefI32};
                    b.result = MHSlot::I32;
                    b.element_tag = 8u;
                    b.is_out_call = true;
                    add_body(m, std::move(b));
                    continue;
                }
                if (sig == MHBytes{0u, 3u, 10u, 10u, 10u, 0x10u, 10u}) {
                    if (!mh_check_param_flags(core, m, {0u, 0u, 2u}))
                        mh_fail(3, m.token, 0, "invalid Math.DivRem(long,long,out long) params");
                    MHBody b{};
                    b.params = {MHSlot::I64, MHSlot::I64, MHSlot::ByRefI64};
                    b.result = MHSlot::I64;
                    b.element_tag = 10u;
                    b.is_out_call = true;
                    add_body(m, std::move(b));
                    continue;
                }
                for (const auto& spec : prim_ints) {
                    if (!mh_match_divrem_tuple_sig(sig, vt2_td, spec.tag)) continue;
                    MHBody b{};
                    const auto slot = mh_slot_for_tag(spec.tag);
                    b.params = {slot, slot};
                    b.result = MHSlot::TupleVal;
                    b.element_tag = spec.tag;
                    b.is_tuple_call = true;
                    add_body(m, std::move(b));
                    break;
                }
                continue;
            }
            if (m.name == "BigMul") {
                if (sig == MHBytes{0u, 3u, 10u, 10u, 10u, 0x10u, 10u}) {
                    if (!mh_check_param_flags(core, m, {0u, 0u, 2u}))
                        mh_fail(3, m.token, 0, "invalid Math.BigMul(long,long,out long) params");
                    MHBody b{};
                    b.params = {MHSlot::I64, MHSlot::I64, MHSlot::ByRefI64};
                    b.result = MHSlot::I64;
                    b.element_tag = 10u;
                    b.is_out_call = true;
                    add_body(m, std::move(b));
                    continue;
                }
                if (sig == MHBytes{0u, 3u, 11u, 11u, 11u, 0x10u, 11u}) {
                    if (!mh_check_param_flags(core, m, {0u, 0u, 2u}))
                        mh_fail(3, m.token, 0, "invalid Math.BigMul(ulong,ulong,out ulong) params");
                    MHBody b{};
                    b.params = {MHSlot::I64, MHSlot::I64, MHSlot::ByRefI64};
                    b.result = MHSlot::I64;
                    b.element_tag = 11u;
                    b.is_out_call = true;
                    add_body(m, std::move(b));
                    continue;
                }
                continue;
            }
            if (m.name.find("BigMul") != std::string::npos &&
                m.name.find("SoftwareFallback") != std::string::npos &&
                sig == MHBytes{0u, 3u, 11u, 11u, 11u, 0x10u, 11u}) {
                if (!mh_check_param_flags(core, m, {0u, 0u, 2u}))
                    mh_fail(3, m.token, 0, "invalid Math BigMul SoftwareFallback params");
                MHBody b{};
                b.params = {MHSlot::I64, MHSlot::I64, MHSlot::ByRefI64};
                b.result = MHSlot::I64;
                b.element_tag = 11u;
                b.is_out_call = true;
                add_body(m, std::move(b));
            }
        }
    }

    // 4. Bind System.MathF::FusedMultiplyAdd (IC)
    const Method* fma_single = nullptr;
    {
        const auto [first, end] = method_range(mathf_td);
        for (uint32_t mrid = first; mrid < end; ++mrid) {
            const Method& m = core.image.methods[mrid - 1u];
            if (m.name == "FusedMultiplyAdd" && mh_method_sig(core, m) == MHBytes{0u, 3u, 12u, 12u, 12u, 12u}) {
                MHBody b{};
                b.params = {MHSlot::F32, MHSlot::F32, MHSlot::F32};
                b.result = MHSlot::F32;
                b.element_tag = 12u;
                b.is_internal_call = true;
                b.internal_service = MHService::MathFFmaSingle;
                fma_single = &m;
                add_body(m, std::move(b));
                break;
            }
        }
    }

    // 5. Bind primitive T.DivRem (10 integer types) + Single/Double.FusedMultiplyAdd (2 types)
    for (const auto& spec : prim_ints) {
        const auto [first, end] = method_range(spec.td);
        for (uint32_t mrid = first; mrid < end; ++mrid) {
            const Method& m = core.image.methods[mrid - 1u];
            if (m.name != "DivRem") continue;
            if (!mh_match_divrem_tuple_sig(mh_method_sig(core, m), vt2_td, spec.tag)) continue;
            MHBody b{};
            const auto slot = mh_slot_for_tag(spec.tag);
            b.params = {slot, slot};
            b.result = MHSlot::TupleVal;
            b.element_tag = spec.tag;
            b.is_tuple_call = true;
            add_body(m, std::move(b));
            break;
        }
    }
    for (const auto& pair : std::array<std::pair<uint32_t, uint8_t>, 2>{{{single_td, uint8_t{12}}, {double_td, uint8_t{13}}}}) {
        const auto [first, end] = method_range(pair.first);
        const uint8_t tag = pair.second;
        for (uint32_t mrid = first; mrid < end; ++mrid) {
            const Method& m = core.image.methods[mrid - 1u];
            if (m.name != "FusedMultiplyAdd") continue;
            if (mh_method_sig(core, m) != MHBytes{0u, 3u, tag, tag, tag, tag}) continue;
            MHBody b{};
            const auto slot = tag == 12u ? MHSlot::F32 : MHSlot::F64;
            b.params = {slot, slot, slot};
            b.result = slot;
            b.element_tag = tag;
            add_body(m, std::move(b));
            break;
        }
    }

    // Verify all 30 expected bodies were found:
    // 1 ValueTuple`2..ctor + 12 Math.DivRem + 10 T.DivRem + 3 Math.BigMul(i8/u8/fallback) + 4 FMA = 30.
    if (!fma_double || !fma_single || prog->bodies.size() != 30u)
        mh_fail(5, 0, 0, "incomplete CoreLib Math helper method inventory");

    // Validate every body's IL, edges, branch targets, and stack types!
    for (auto& body : prog->bodies) {
        mh_validate_body(core, *prog, body, bmi2_x64_td, bmi2_supported, bmi2_mul_noflags,
                         fma_double, fma_single);
    }
    return prog;
}

LinkedMathHelpers::LinkedMathHelpers(std::shared_ptr<const Program> program, uint32_t target_token)
    : program_(std::move(program)) {
    if (!program_) mh_fail(5, target_token, 0, "missing Math helper program");
    const auto it = program_->token_to_body.find(target_token);
    if (it == program_->token_to_body.end())
        mh_fail(5, target_token, 0, "unsupported Math helper target method");
    entry_index_ = it->second;
}

const Method& LinkedMathHelpers::target() const {
    return *program_->bodies[entry_index_].method;
}

const Image& LinkedMathHelpers::image() const {
    return *program_->image;
}

size_t LinkedMathHelpers::program_bytes() const {
    return program_->total_bytes;
}

bool LinkedMathHelpers::is_internal_call() const {
    return program_->bodies[entry_index_].is_internal_call;
}

uint8_t LinkedMathHelpers::element_tag() const {
    return program_->bodies[entry_index_].element_tag;
}

LinkedMathHelpers::Outcome LinkedMathHelpers::execute(
    const uint64_t* args, size_t arg_count, uint64_t& budget,
    uint32_t depth, const LinkedManifest::Trace& trace) const {
    const auto& entry = program_->bodies[entry_index_];
    Outcome out{};

    if (entry.is_internal_call) {
        if (arg_count != 3u) mh_fail(3, entry.method->token, 0, "invalid FMA arg count", program_->image);
        if (!budget) mh_fail(7, entry.method->token, 0, "Math helper step budget", program_->image);
        --budget;
        if (entry.internal_service == MHService::MathFmaDouble) {
            double a = 0, b = 0, c = 0;
            std::memcpy(&a, &args[0], sizeof(a));
            std::memcpy(&b, &args[1], sizeof(b));
            std::memcpy(&c, &args[2], sizeof(c));
            const double r = std::fma(a, b, c);
            std::memcpy(&out.first, &r, sizeof(r));
            out.kind = ResultKind::F64;
            return out;
        }
        if (entry.internal_service == MHService::MathFFmaSingle) {
            const uint32_t ua = static_cast<uint32_t>(args[0]);
            const uint32_t ub = static_cast<uint32_t>(args[1]);
            const uint32_t uc = static_cast<uint32_t>(args[2]);
            float a = 0, b = 0, c = 0;
            std::memcpy(&a, &ua, sizeof(a));
            std::memcpy(&b, &ub, sizeof(b));
            std::memcpy(&c, &uc, sizeof(c));
            const float r = std::fmaf(a, b, c);
            uint32_t rb = 0;
            std::memcpy(&rb, &r, sizeof(rb));
            out.first = rb;
            out.kind = ResultKind::F32;
            return out;
        }
        mh_fail(3, entry.method->token, 0, "unknown Math InternalCall service", program_->image);
    }

    if (arg_count != entry.params.size())
        mh_fail(3, entry.method->token, 0, "invalid Math helper arg count", program_->image);
    std::array<MHVal, 4> margs{};
    for (size_t i = 0; i < arg_count; ++i) {
        const auto slot = entry.params[i];
        if (slot == MHSlot::ByRefI32 || slot == MHSlot::ByRefI64) {
            margs[i] = {slot, 0u, 0u, 0u};
        } else {
            uint64_t val = args[i];
            if (slot == MHSlot::I32 || slot == MHSlot::F32) val = static_cast<uint32_t>(val);
            margs[i] = {slot, val, 0u, 0u};
        }
    }

    uint64_t out_val = 0;
    bool wrote_out = false;
    uint64_t t1 = 0, t2 = 0;
    const MHVal ret = mh_exec_body(*program_, entry_index_, margs.data(), arg_count,
                                   out_val, wrote_out, t1, t2, budget, depth, trace);
    out.wrote_out = wrote_out;
    out.out_value = out_val;
    out.out_wide = entry.is_out_call && mh_tag_is_wide(entry.element_tag);

    if (entry.is_tuple_call) {
        out.first = ret.bits;
        out.second = ret.second;
        if (entry.element_tag == 8u) out.kind = ResultKind::TupleI32;
        else if (mh_tag_is_wide(entry.element_tag)) out.kind = ResultKind::PairI64;
        else out.kind = ResultKind::PairI32;
    } else if (entry.result == MHSlot::I32) {
        out.kind = ResultKind::I32;
        out.first = static_cast<uint32_t>(ret.bits);
    } else if (entry.result == MHSlot::I64) {
        out.kind = ResultKind::I64;
        out.first = ret.bits;
    } else if (entry.result == MHSlot::F32) {
        out.kind = ResultKind::F32;
        out.first = static_cast<uint32_t>(ret.bits);
    } else if (entry.result == MHSlot::F64) {
        out.kind = ResultKind::F64;
        out.first = ret.bits;
    } else {
        mh_fail(3, entry.method->token, 0, "unexpected Math helper result slot", program_->image);
    }
    return out;
}

}  // namespace novaclr::vm::typed
