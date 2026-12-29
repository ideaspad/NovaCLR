#include "vm/typed/linked_stack.h"
#include "vm/typed/linked_resource.h"

#include "metadata/generic_constraints.h"
#include "metadata/user_string.h"
#include "vm/numeric/float_ops.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <string_view>

namespace novaclr::vm::typed {
namespace linked_stack_detail {

using E = metadata::ElementType;
using metadata::TypeNode;

constexpr uint32_t rid_mask = 0x00ffffffu;
constexpr uint32_t max_stack_depth = 16;
constexpr uint32_t max_body_size = 512;
constexpr std::string_view collections_identity =
    "System.Collections, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
constexpr std::string_view core_identity =
    "System.Private.CoreLib, Version=10.0.0.0, Culture=neutral, PublicKeyToken=7cec85d7bea7798e, Flags=0";
constexpr std::string_view stack_full_name = "System.Collections.Generic.Stack`1";

inline int32_t to_i32(uint32_t bits) noexcept {
    int32_t out = 0;
    std::memcpy(&out, &bits, sizeof(out));
    return out;
}

void req(bool ok, const char* reason) {
    if (!ok) throw metadata::ParseError{5, 0, reason};
}

bool type_var0(const TypeNode& n) { return n.kind == E::Var && n.variable == 0; }
bool sz_array_of(const TypeNode& n, bool (*elem)(const TypeNode&)) {
    return n.kind == E::SzArray && n.children.size() == 1 && elem(n.children[0]);
}

bool same_blob(const Module& mod, metadata::FileRange a, metadata::FileRange b) {
    const auto* d = mod.image.bytes.data();
    return a.size == b.size && std::equal(d + a.offset, d + a.offset + a.size, d + b.offset);
}

const Method& check_method_def(const Module& mod, uint32_t token) {
    const auto row = token & rid_mask;
    req((token >> 24) == 6 && row && row <= mod.image.methods.size(), "expected Stack MethodDef");
    const auto& m = mod.image.methods[row - 1];
    const auto& t = mod.tables;
    const auto blob = t.blob(t.get(6, row, 4));
    req(m.token == token && t.get(6, row, 0) == m.rva &&
        t.get(6, row, 1) == m.impl_flags && t.get(6, row, 2) == m.flags &&
        t.string(t.get(6, row, 3)) == m.name && blob.offset == m.signature_offset &&
        blob.size == m.signature_size, "Stack MethodDef metadata mismatch");
    return m;
}

uint32_t find_type_def(const Module& mod, std::string_view ns, std::string_view name) {
    const auto& t = mod.tables;
    uint32_t found = 0;
    for (uint32_t r = 1; r <= t.count(2); ++r) {
        if (t.string(t.get(2, r, 1)) == name && t.string(t.get(2, r, 2)) == ns) {
            req(!found, "ambiguous TypeDef");
            found = 0x02000000u | r;
        }
    }
    return found;
}

const Method* find_method(const Module& mod, uint32_t type_def, std::string_view name,
                          const std::function<bool(const Method&, const metadata::MethodSignatureTree&)>& pred) {
    const auto& t = mod.tables;
    metadata::MethodSignatureReader reader(mod.pe, t);
    const auto row = type_def & rid_mask;
    const auto start = t.get(2, row, 5);
    const auto end = row == t.count(2) ? t.count(6) + 1 : t.get(2, row + 1, 5);
    const Method* found = nullptr;
    for (uint32_t i = start; i < end; ++i) {
        if (t.string(t.get(6, i, 3)) != name) continue;
        const auto& m = check_method_def(mod, 0x06000000u | i);
        const auto sig = reader.read(m.token);
        if (!pred(m, sig)) continue;
        req(!found, "ambiguous Stack dependency method");
        found = &m;
    }
    return found;
}

std::u16string read_us(const Module& mod, uint32_t token) {
    req((token >> 24) == 0x70u, "expected user string token");
    return metadata::UserStringHeap(mod.pe).read(token, 0);
}

std::pair<std::string_view, std::string_view> member_ref_owner_name(const Module& mod, uint32_t token,
                                                                    std::string_view& member_name) {
    const auto& t = mod.tables;
    const auto rid = token & rid_mask;
    req((token >> 24) == 10 && rid && rid <= t.count(10), "expected MemberRef");
    member_name = t.string(t.get(10, rid, 1));
    const auto parent = t.get(10, rid, 0);
    const auto tag = parent & 7u;
    const auto pr = parent >> 3;
    if (tag == 1 && pr && pr <= t.count(1)) {
        return {t.string(t.get(1, pr, 2)), t.string(t.get(1, pr, 1))};
    }
    if (tag == 0 && pr && pr <= t.count(2)) {
        return {t.string(t.get(2, pr, 2)), t.string(t.get(2, pr, 1))};
    }
    if (tag == 4 && pr && pr <= t.count(27)) {
        const auto spec = metadata::read_type_spec(mod.pe, t, 0x1b000000u | pr, {1, 1});
        if (spec.type.kind == E::GenericInst && !spec.type.children.empty()) {
            const auto& head = spec.type.children[0];
            const auto hr = head.type_token & rid_mask;
            if ((head.type_token >> 24) == 2 && hr && hr <= t.count(2))
                return {t.string(t.get(2, hr, 2)), t.string(t.get(2, hr, 1))};
            if ((head.type_token >> 24) == 1 && hr && hr <= t.count(1))
                return {t.string(t.get(1, hr, 2)), t.string(t.get(1, hr, 1))};
        }
    }
    return {{}, {}};
}

std::u16string format_i32(int32_t v) {
    std::string s = std::to_string(v);
    return std::u16string(s.begin(), s.end());
}

std::u16string sr_format(std::u16string_view fmt, const std::u16string* args, size_t count) {
    std::u16string out;
    out.reserve(fmt.size() + 32);
    for (size_t i = 0; i < fmt.size(); ++i) {
        if (fmt[i] == u'{' && i + 2 < fmt.size() && fmt[i + 2] == u'}' &&
            fmt[i + 1] >= u'0' && fmt[i + 1] <= u'9') {
            const size_t idx = static_cast<size_t>(fmt[i + 1] - u'0');
            if (idx < count) out += args[idx];
            i += 2;
        } else {
            out.push_back(fmt[i]);
        }
    }
    return out;
}

Type element_value_type(uint8_t element) {
    switch (static_cast<E>(element)) {
    case E::I4: return {Kind::I32};
    case E::I8: return {Kind::I64};
    case E::String: return {Kind::String};
    case E::Object: return {Kind::Object};
    default: throw metadata::ParseError{5, 0, "unsupported Stack<T> element"};
    }
}

Type element_array_type(uint8_t element) {
    switch (static_cast<E>(element)) {
    case E::I4: return {Kind::Array};
    case E::I8: return {Kind::LongArray};
    case E::String: return {Kind::StringArray};
    case E::Object: return {Kind::ObjectArray};
    default: throw metadata::ParseError{5, 0, "unsupported Stack<T> array"};
    }
}

Type element_out_type(uint8_t element) {
    switch (static_cast<E>(element)) {
    case E::I4: return {Kind::ByRef};
    case E::I8: return {Kind::NativeAddress, 0};
    case E::String: return {Kind::ReferenceAddress, 0};
    case E::Object: return {Kind::ReferenceAddress, static_cast<uint32_t>(Kind::Object)};
    default: throw metadata::ParseError{5, 0, "unsupported Stack<T> out parameter"};
    }
}

bool is_branch_op(uint32_t op) {
    return (op >= 0x2bu && op <= 0x44u);
}

bool is_unconditional_terminator(uint32_t op) {
    return op == 0x2au || op == 0x7au || op == 0x2bu || op == 0x38u;
}

}  // namespace linked_stack_detail

bool LinkedStack::candidate_name(std::string_view name) noexcept {
    return name == ".ctor" || name == "get_Count" || name == "get_Capacity" ||
           name == "Clear" || name == "Contains" || name == "CopyTo" ||
           name == "TrimExcess" || name == "Peek" || name == "TryPeek" ||
           name == "Pop" || name == "TryPop" || name == "Push" ||
           name == "EnsureCapacity" || name == "ToArray";
}

size_t LinkedStack::bytes() const noexcept {
    size_t total = empty_array_ ? empty_array_->bytes() : 0;
    for (const auto& b : bodies_) {
        if (b.fn.method) total += b.fn.method->il_size;
    }
    return total;
}

struct LinkedStack::Binder {
    LinkedStack& self;
    const Module& col;
    const Module& core;
    uint8_t elem;
    uint32_t stack_td = 0;
    uint32_t fx_sr_td = 0;
    uint32_t col_sr_td = 0;
    uint32_t core_array_td = 0;
    uint32_t core_obj_td = 0;
    uint32_t field_array = 0;
    uint32_t field_size = 0;
    uint32_t field_version = 0;
    std::array<bool, BodyCount> bound{};
    std::array<const Method*, BodyCount> methods{};

    Binder(LinkedStack& owner, const Module& collections_mod, const Module& core_mod,
           const Method& root_method, uint8_t tag)
        : self(owner), col(collections_mod), core(core_mod), elem(tag) {
        using namespace linked_stack_detail;
        req(metadata::token_identity(col.pe, col.tables) == collections_identity, "unexpected System.Collections identity");
        req(metadata::token_identity(core.pe, core.tables) == core_identity, "unexpected CoreLib identity");
        req(elem == static_cast<uint8_t>(E::I4) || elem == static_cast<uint8_t>(E::I8) ||
            elem == static_cast<uint8_t>(E::String) || elem == static_cast<uint8_t>(E::Object),
            "unsupported Stack<T> type argument");

        stack_td = col.owners.at(root_method.token);
        const auto row = stack_td & rid_mask;
        const auto& cls = col.classes.at(stack_td);
        metadata::MethodSignatureReader col_reader(col.pe, col.tables);
        req(!cls.enclosing && cls.attributes == 0x102001u && cls.generic &&
            col_reader.type_arity(stack_td) == 1 &&
            col.tables.string(col.tables.get(2, row, 1)) == "Stack`1" &&
            col.tables.string(col.tables.get(2, row, 2)) == "System.Collections.Generic",
            "unsupported Stack<T> declaring type");
        TypeNode targ;
        targ.kind = static_cast<E>(elem);
        metadata::validate_generic_constraints(col.pe, col.tables, stack_td, {targ});

        // Verify exact instance layout: _array (!0[]), _size (int), _version (int), no .cctor.
        const auto fstart = col.tables.get(2, row, 4);
        const auto fend = row == col.tables.count(2) ? col.tables.count(4) + 1 : col.tables.get(2, row + 1, 4);
        size_t seen = 0;
        for (uint32_t f = fstart; f < fend; ++f) {
            const auto attr = col.tables.get(4, f, 0);
            if (attr & 0x10u) continue; // static const (DefaultCapacity = 4)
            const auto fname = col.tables.string(col.tables.get(4, f, 1));
            const auto ftok = 0x04000000u | f;
            const auto fsig = col_reader.read_field(ftok);
            req(col.owners.at(ftok) == stack_td && (attr & 0x07u) == 1u, "invalid Stack<T> field");
            if (fname == "_array") {
                req(!field_array && sz_array_of(fsig.type, type_var0), "invalid Stack._array field");
                field_array = ftok;
            } else if (fname == "_size") {
                req(!field_size && fsig.type.kind == E::I4, "invalid Stack._size field");
                field_size = ftok;
            } else if (fname == "_version") {
                req(!field_version && fsig.type.kind == E::I4, "invalid Stack._version field");
                field_version = ftok;
            } else {
                req(false, "unexpected Stack<T> instance field");
            }
            ++seen;
        }
        req(seen == 3 && field_array && field_size && field_version, "incomplete Stack<T> layout");

        const auto mstart = col.tables.get(2, row, 5);
        const auto mend = row == col.tables.count(2) ? col.tables.count(6) + 1 : col.tables.get(2, row + 1, 5);
        for (uint32_t m = mstart; m < mend; ++m) {
            req(col.tables.string(col.tables.get(6, m, 3)) != ".cctor", "unexpected Stack<T> .cctor");
        }

        fx_sr_td = find_type_def(col, "FxResources.System.Collections", "SR");
        col_sr_td = find_type_def(col, "System", "SR");
        core_array_td = find_type_def(core, "System", "Array");
        core_obj_td = find_type_def(core, "System", "Object");
        req(fx_sr_td && col_sr_td && core_array_td && core_obj_td, "missing framework types for Stack<T>");

        classify_root(root_method);
        bind_body(self.root_, col, root_method);
    }

    void classify_root(const Method& m) {
        using namespace linked_stack_detail;
        check_method_def(col, m.token);
        metadata::MethodSignatureReader reader(col.pe, col.tables);
        const auto sig = reader.read(m.token);
        const auto& ch = sig.signature.children;
        req(!sig.generic_arity && sig.signature.calling_convention == 0x20 && !ch.empty(),
            "unsupported Stack<T> root signature");
        const auto tv = element_value_type(elem);
        const auto ta = element_array_type(elem);
        const auto to = element_out_type(elem);

        auto set_entry = [&](Entry e, Body b, Type ret, std::vector<Type> params) {
            self.entry_ = e;
            self.root_ = b;
            self.signature_ = Signature{ret, std::move(params), true};
            methods[b] = &m;
        };

        if (m.name == ".ctor" && ch.size() == 1 && ch[0].kind == E::Void) {
            set_entry(Entry::Ctor0, BCtor0, {}, {});
        } else if (m.name == ".ctor" && ch.size() == 2 && ch[0].kind == E::Void && ch[1].kind == E::I4) {
            set_entry(Entry::CtorCap, BCtorCap, {}, {{Kind::I32}});
        } else if (m.name == "get_Count" && ch.size() == 1 && ch[0].kind == E::I4) {
            set_entry(Entry::GetCount, BGetCount, {Kind::I32}, {});
        } else if (m.name == "get_Capacity" && ch.size() == 1 && ch[0].kind == E::I4) {
            set_entry(Entry::GetCapacity, BGetCapacity, {Kind::I32}, {});
        } else if (m.name == "Clear" && ch.size() == 1 && ch[0].kind == E::Void) {
            set_entry(Entry::Clear, BClear, {}, {});
        } else if (m.name == "Contains" && ch.size() == 2 && ch[0].kind == E::Boolean && type_var0(ch[1])) {
            set_entry(Entry::Contains, BContains, {Kind::I32}, {tv});
        } else if (m.name == "CopyTo" && ch.size() == 3 && ch[0].kind == E::Void &&
                   sz_array_of(ch[1], type_var0) && ch[2].kind == E::I4) {
            set_entry(Entry::CopyTo, BCopyTo, {}, {ta, {Kind::I32}});
        } else if (m.name == "TrimExcess" && ch.size() == 1 && ch[0].kind == E::Void) {
            set_entry(Entry::TrimExcess0, BTrimExcess0, {}, {});
        } else if (m.name == "TrimExcess" && ch.size() == 2 && ch[0].kind == E::Void && ch[1].kind == E::I4) {
            set_entry(Entry::TrimExcessCap, BTrimExcessCap, {}, {{Kind::I32}});
        } else if (m.name == "Peek" && ch.size() == 1 && type_var0(ch[0])) {
            set_entry(Entry::Peek, BPeek, tv, {});
        } else if (m.name == "TryPeek" && ch.size() == 2 && ch[0].kind == E::Boolean &&
                   ch[1].kind == E::ByRef && ch[1].children.size() == 1 && type_var0(ch[1].children[0])) {
            set_entry(Entry::TryPeek, BTryPeek, {Kind::I32}, {to});
        } else if (m.name == "Pop" && ch.size() == 1 && type_var0(ch[0])) {
            set_entry(Entry::Pop, BPop, tv, {});
        } else if (m.name == "TryPop" && ch.size() == 2 && ch[0].kind == E::Boolean &&
                   ch[1].kind == E::ByRef && ch[1].children.size() == 1 && type_var0(ch[1].children[0])) {
            set_entry(Entry::TryPop, BTryPop, {Kind::I32}, {to});
        } else if (m.name == "Push" && ch.size() == 2 && ch[0].kind == E::Void && type_var0(ch[1])) {
            set_entry(Entry::Push, BPush, {}, {tv});
        } else if (m.name == "EnsureCapacity" && ch.size() == 2 && ch[0].kind == E::I4 && ch[1].kind == E::I4) {
            set_entry(Entry::EnsureCapacity, BEnsureCapacity, {Kind::I32}, {{Kind::I32}});
        } else if (m.name == "ToArray" && ch.size() == 1 && sz_array_of(ch[0], type_var0)) {
            set_entry(Entry::ToArray, BToArray, ta, {});
        } else {
            req(false, "unsupported Stack<T> method overload");
        }
    }

    uint32_t intern_string(std::u16string text) {
        for (size_t i = 0; i < self.strings_.size(); ++i) {
            if (self.strings_[i] == text) return static_cast<uint32_t>(i + 1);
        }
        self.strings_.push_back(std::move(text));
        return static_cast<uint32_t>(self.strings_.size());
    }

    void cache_col_resource(const std::u16string& key) {
        for (const auto& kv : self.col_resources_) if (kv.first == key) return;
        self.col_resources_.emplace_back(key, linked_resource(col, fx_sr_td, key));
    }

    void cache_core_resource(const std::u16string& key) {
        for (const auto& kv : self.core_resources_) if (kv.first == key) return;
        self.core_resources_.emplace_back(key, linked_resource(core, key));
    }

    FieldTag check_stack_field(uint32_t token) const {
        using namespace linked_stack_detail;
        const auto& t = col.tables;
        const auto rid = token & rid_mask;
        req((token >> 24) == 10 && rid && rid <= t.count(10), "expected Stack field MemberRef");
        const auto parent = t.get(10, rid, 0);
        req((parent & 7u) == 4, "expected Stack<T> TypeSpec field parent");
        const auto spec = metadata::read_type_spec(col.pe, t, 0x1b000000u | (parent >> 3), {1, 0});
        req(spec.type.kind == E::GenericInst && spec.type.children.size() == 2 &&
            spec.type.children[0].kind == E::Class && spec.type.children[0].type_token == stack_td &&
            type_var0(spec.type.children[1]), "wrong Stack<T> field owner");
        const auto name = t.string(t.get(10, rid, 1));
        const auto sig = t.blob(t.get(10, rid, 2));
        if (name == "_array" && same_blob(col, sig, t.blob(t.get(4, field_array & rid_mask, 2))))
            return FieldTag::Array;
        if (name == "_size" && same_blob(col, sig, t.blob(t.get(4, field_size & rid_mask, 2))))
            return FieldTag::Size;
        if (name == "_version" && same_blob(col, sig, t.blob(t.get(4, field_version & rid_mask, 2))))
            return FieldTag::Version;
        req(false, "unknown Stack<T> field");
        return FieldTag::None;
    }

    const Method& resolve_col_stack_method(uint32_t mr_token, std::string_view expected_name) const {
        using namespace linked_stack_detail;
        const auto& t = col.tables;
        const auto rid = mr_token & rid_mask;
        req((mr_token >> 24) == 10 && rid && rid <= t.count(10), "expected Stack helper MemberRef");
        const auto parent = t.get(10, rid, 0);
        req((parent & 7u) == 4, "expected constructed Stack<T> helper");
        const auto spec = metadata::read_type_spec(col.pe, t, 0x1b000000u | (parent >> 3), {1, 0});
        req(spec.type.kind == E::GenericInst && spec.type.children.size() == 2 &&
            spec.type.children[0].kind == E::Class && spec.type.children[0].type_token == stack_td &&
            type_var0(spec.type.children[1]), "wrong Stack<T> helper owner");
        req(t.string(t.get(10, rid, 1)) == expected_name, "unexpected Stack helper name");
        const auto sig = t.blob(t.get(10, rid, 2));
        const auto row = stack_td & rid_mask;
        const auto start = t.get(2, row, 5);
        const auto end = row == t.count(2) ? t.count(6) + 1 : t.get(2, row + 1, 5);
        for (uint32_t m = start; m < end; ++m) {
            if (t.string(t.get(6, m, 3)) != expected_name) continue;
            const auto& md = check_method_def(col, 0x06000000u | m);
            if (same_blob(col, sig, {md.signature_offset, md.signature_size})) return md;
        }
        req(false, "missing Stack<T> internal helper");
        return col.image.methods[0];
    }

    Edge resolve_call(Body caller, const Module& mod, const Instruction& ins) {
        using namespace linked_stack_detail;
        const bool in_col = (&mod == &col);
        const uint32_t tok = ins.operand;
        const uint32_t tbl = tok >> 24;
        const auto& t = mod.tables;

        // Extract underlying MemberRef/MethodDef + optional MethodSpec instantiation.
        uint32_t base_tok = tok;
        if (tbl == 43) {
            const auto rid = tok & rid_mask;
            req(rid && rid <= t.count(43), "invalid MethodSpec");
            const auto mref = t.get(43, rid, 0);
            base_tok = ((mref & 1u) ? 0x0a000000u : 0x06000000u) | (mref >> 1);
        }

        if (in_col) {
            if ((base_tok >> 24) == 6) {
                const auto& md = check_method_def(col, base_tok);
                if (col.owners.at(md.token) == col_sr_td) {
                    if (md.name == "get_InvalidOperation_EmptyStack") {
                        bind_body(BSrEmptyStack, col, md);
                        return {BSrEmptyStack, Service::None, FieldTag::None, &md, &col.image, 0};
                    }
                    if (md.name == "get_ArgumentOutOfRange_IndexMustBeLessOrEqual") {
                        bind_body(BSrIndexRange, col, md);
                        return {BSrIndexRange, Service::None, FieldTag::None, &md, &col.image, 0};
                    }
                    if (md.name == "get_Argument_InvalidOffLen") {
                        bind_body(BSrInvalidOffLen, col, md);
                        return {BSrInvalidOffLen, Service::None, FieldTag::None, &md, &col.image, 0};
                    }
                    if (md.name == "GetResourceString" && md.parameter_count == 1) {
                        return {BodyCount, Service::ColSrGetResource, FieldTag::None, &md, &col.image, 0};
                    }
                }
                req(false, "unbound System.Collections MethodDef");
            }

            std::string_view mname;
            const auto [ns, tname] = member_ref_owner_name(col, base_tok, mname);
            if (ns == "System.Collections.Generic" && tname == "Stack`1") {
                if (mname == "PushWithResize") {
                    const auto& md = resolve_col_stack_method(base_tok, "PushWithResize");
                    bind_body(BPushWithResize, col, md);
                    return {BPushWithResize, Service::None, FieldTag::None, &md, &col.image, 0};
                }
                if (mname == "Grow") {
                    const auto& md = resolve_col_stack_method(base_tok, "Grow");
                    bind_body(BGrow, col, md);
                    return {BGrow, Service::None, FieldTag::None, &md, &col.image, 0};
                }
                if (mname == "ThrowForEmptyStack") {
                    const auto& md = resolve_col_stack_method(base_tok, "ThrowForEmptyStack");
                    bind_body(BThrowEmpty, col, md);
                    return {BThrowEmpty, Service::None, FieldTag::None, &md, &col.image, 0};
                }
                req(false, "unexpected Stack<T> internal call");
            }
            if (ns == "System" && tname == "Object" && mname == ".ctor") {
                const auto* md = find_method(core, core_obj_td, ".ctor", [](const Method& m, const auto& s) {
                    return !s.generic_arity && m.parameter_count == 0;
                });
                req(md != nullptr, "missing Object..ctor");
                bind_body(BObjectCtor, core, *md);
                return {BObjectCtor, Service::None, FieldTag::None, md, &core.image, 0};
            }
            if (ns == "System" && tname == "Array" && mname == "Empty" && tbl == 43) {
                const auto* md = find_method(core, core_array_td, "Empty", [](const Method& m, const auto& s) {
                    return s.generic_arity == 1 && m.parameter_count == 0;
                });
                req(md != nullptr, "missing Array.Empty");
                if (!self.empty_array_) {
                    self.empty_array_ = std::make_unique<LinkedArrayEmpty>(
                        core, md->token, core_array_td, element_array_type(elem).kind);
                }
                bind_body(BArrayEmpty, core, *md);
                return {BArrayEmpty, Service::None, FieldTag::None, md, &core.image, 0};
            }
            if (ns == "System" && tname == "Array" && mname == "get_MaxLength") {
                const auto* md = find_method(core, core_array_td, "get_MaxLength", [](const Method& m, const auto& s) {
                    return !s.generic_arity && m.parameter_count == 0;
                });
                req(md != nullptr, "missing Array.get_MaxLength");
                bind_body(BArrayMaxLength, core, *md);
                return {BArrayMaxLength, Service::None, FieldTag::None, md, &core.image, 0};
            }
            if (ns == "System" && tname == "Array" && mname == "Resize" && tbl == 43) {
                const auto* md = find_method(core, core_array_td, "Resize", [](const Method& m, const auto& s) {
                    return s.generic_arity == 1 && m.parameter_count == 2;
                });
                req(md != nullptr, "missing Array.Resize");
                bind_body(BArrayResize, core, *md);
                return {BArrayResize, Service::None, FieldTag::None, md, &core.image, 0};
            }
            if (ns == "System" && tname == "Array" && mname == "Clear") {
                const auto* md = find_method(core, core_array_td, "Clear", [](const Method& m, const auto& s) {
                    return !s.generic_arity && m.parameter_count == 3;
                });
                req(md != nullptr, "missing Array.Clear");
                bind_body(BArrayClear, core, *md);
                return {BArrayClear, Service::None, FieldTag::None, md, &core.image, 0};
            }
            if (ns == "System" && tname == "Array" && mname == "LastIndexOf" && tbl == 43) {
                const auto* md = find_method(core, core_array_td, "LastIndexOf", [](const Method& m, const auto& s) {
                    return s.generic_arity == 1 && m.parameter_count == 3;
                });
                req(md != nullptr, "missing Array.LastIndexOf(3)");
                bind_body(BArrayLastIndexOf3, core, *md);
                return {BArrayLastIndexOf3, Service::None, FieldTag::None, md, &core.image, 0};
            }
            if (ns == "System.Runtime.CompilerServices" && tname == "RuntimeHelpers" &&
                mname == "IsReferenceOrContainsReferences" && tbl == 43) {
                const auto rh = find_type_def(core, "System.Runtime.CompilerServices", "RuntimeHelpers");
                const auto* md = rh ? find_method(core, rh, "IsReferenceOrContainsReferences",
                    [](const Method& m, const auto& s) { return s.generic_arity == 1 && m.parameter_count == 0; }) : nullptr;
                req(md != nullptr, "missing RuntimeHelpers.IsReferenceOrContainsReferences");
                return {BodyCount, Service::IsRefOrContainsRefs, FieldTag::None, md, &core.image, 0};
            }
            if (ns == "System" && tname == "ArgumentNullException" && mname == "ThrowIfNull") {
                const auto td = find_type_def(core, "System", "ArgumentNullException");
                const auto* md = td ? find_method(core, td, "ThrowIfNull", [](const Method& m, const auto& s) {
                    return !s.generic_arity && m.parameter_count == 2 &&
                           s.signature.children.size() == 3 && s.signature.children[1].kind == E::Object &&
                           s.signature.children[2].kind == E::String;
                }) : nullptr;
                req(md != nullptr, "missing ArgumentNullException.ThrowIfNull");
                bind_body(BArgNullThrowIfNull, core, *md);
                return {BArgNullThrowIfNull, Service::None, FieldTag::None, md, &core.image, 0};
            }
            if (ns == "System" && tname == "ArgumentOutOfRangeException" && mname == "ThrowIfNegative" && tbl == 43) {
                const auto td = find_type_def(core, "System", "ArgumentOutOfRangeException");
                const auto* md = td ? find_method(core, td, "ThrowIfNegative", [](const Method& m, const auto& s) {
                    return s.generic_arity == 1 && m.parameter_count == 2;
                }) : nullptr;
                req(md != nullptr, "missing ArgumentOutOfRangeException.ThrowIfNegative");
                bind_body(BArgRangeThrowIfNeg, core, *md);
                return {BArgRangeThrowIfNeg, Service::None, FieldTag::None, md, &core.image, 0};
            }
            if (ns == "System" && tname == "ArgumentOutOfRangeException" && mname == "ThrowIfLessThan" && tbl == 43) {
                const auto td = find_type_def(core, "System", "ArgumentOutOfRangeException");
                const auto* md = td ? find_method(core, td, "ThrowIfLessThan", [](const Method& m, const auto& s) {
                    return s.generic_arity == 1 && m.parameter_count == 3;
                }) : nullptr;
                req(md != nullptr, "missing ArgumentOutOfRangeException.ThrowIfLessThan");
                bind_body(BArgRangeThrowIfLess, core, *md);
                return {BArgRangeThrowIfLess, Service::None, FieldTag::None, md, &core.image, 0};
            }
            if (ins.op == 0x73 && ns == "System" && tname == "InvalidOperationException" && mname == ".ctor") {
                const auto td = find_type_def(core, "System", "InvalidOperationException");
                const auto* md = td ? find_method(core, td, ".ctor", [](const Method& m, const auto& s) {
                    return !s.generic_arity && m.parameter_count == 1 &&
                           s.signature.children.size() == 2 && s.signature.children[1].kind == E::String;
                }) : nullptr;
                req(md != nullptr, "missing InvalidOperationException..ctor(string)");
                return {BodyCount, Service::CtorInvalidOp, FieldTag::None, md, &core.image, 0};
            }
            if (ins.op == 0x73 && ns == "System" && tname == "ArgumentException" && mname == ".ctor") {
                const auto td = find_type_def(core, "System", "ArgumentException");
                const auto* md = td ? find_method(core, td, ".ctor", [](const Method& m, const auto& s) {
                    return !s.generic_arity && m.parameter_count == 1 &&
                           s.signature.children.size() == 2 && s.signature.children[1].kind == E::String;
                }) : nullptr;
                req(md != nullptr, "missing ArgumentException..ctor(string)");
                return {BodyCount, Service::CtorArgMsg, FieldTag::None, md, &core.image, 0};
            }
            if (ins.op == 0x73 && ns == "System" && tname == "ArgumentOutOfRangeException" && mname == ".ctor") {
                const auto td = find_type_def(core, "System", "ArgumentOutOfRangeException");
                const auto* md = td ? find_method(core, td, ".ctor", [](const Method& m, const auto& s) {
                    return !s.generic_arity && m.parameter_count == 3 &&
                           s.signature.children.size() == 4 && s.signature.children[1].kind == E::String &&
                           s.signature.children[2].kind == E::Object && s.signature.children[3].kind == E::String;
                }) : nullptr;
                req(md != nullptr, "missing ArgumentOutOfRangeException..ctor(string, object, string)");
                return {BodyCount, Service::CtorArgRangeParamValMsg, FieldTag::None, md, &core.image, 0};
            }
            req(false, "unbound System.Collections external call");
        }

        // CoreLib internal calls
        if ((base_tok >> 24) == 6) {
            const auto& md = check_method_def(core, base_tok);
            const auto full = std::string_view(md.type);
            const auto name = std::string_view(md.name);
            if (full == "System.Math" && name == "Min" && md.parameter_count == 2) {
                bind_body(BMathMin, core, md);
                return {BMathMin, Service::None, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.Array" && name == "LastIndexOf" && md.parameter_count == 4) {
                bind_body(BArrayLastIndexOf4, core, md);
                return {BArrayLastIndexOf4, Service::None, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.String" && name == "Equals" && md.parameter_count == 2) {
                bind_body(BStringEquals, core, md);
                return {BStringEquals, Service::None, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.String" && name == "get_Length" && md.parameter_count == 0) {
                return {BodyCount, Service::StringLength, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.String" && name == "EqualsHelper" && md.parameter_count == 2) {
                return {BodyCount, Service::StringEqualsHelper, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.Object" && name == "Equals" && md.parameter_count == 1) {
                return {BodyCount, Service::ObjectEquals, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.ArgumentNullException" && name == "Throw" && md.parameter_count == 1) {
                bind_body(BArgNullThrow, core, md);
                return {BArgNullThrow, Service::None, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.ArgumentNullException" && name == ".ctor" && md.parameter_count == 1) {
                return {BodyCount, Service::CtorArgNullParam, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.ArgumentOutOfRangeException" && name == "ThrowNegative" && md.parameter_count == 2) {
                bind_body(BArgRangeThrowNeg, core, md);
                return {BArgRangeThrowNeg, Service::None, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.ArgumentOutOfRangeException" && name == "ThrowLess" && md.parameter_count == 3) {
                bind_body(BArgRangeThrowLess, core, md);
                return {BArgRangeThrowLess, Service::None, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.ArgumentOutOfRangeException" && name == ".ctor" && md.parameter_count == 3) {
                return {BodyCount, Service::CtorArgRangeParamValMsg, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.SR" && name == "get_ArgumentOutOfRange_Generic_MustBeNonNegative") {
                bind_body(BCoreSrNonNeg, core, md);
                return {BCoreSrNonNeg, Service::None, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.SR" && name == "get_ArgumentOutOfRange_Generic_MustBeGreaterOrEqual") {
                bind_body(BCoreSrGreaterOrEq, core, md);
                return {BCoreSrGreaterOrEq, Service::None, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.SR" && name == "GetResourceString") {
                return {BodyCount, Service::CoreSrGetResource, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.SR" && name == "Format" && md.parameter_count == 3) {
                return {BodyCount, Service::CoreSrFormat2, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.SR" && name == "Format" && md.parameter_count == 4) {
                return {BodyCount, Service::CoreSrFormat3, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.Runtime.InteropServices.MemoryMarshal" && name == "GetArrayDataReference") {
                return {BodyCount, Service::GetArrayDataRef, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.Buffer" && name == "Memmove") {
                return {BodyCount, Service::BufferMemmove, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.Runtime.CompilerServices.RuntimeHelpers" && name == "IsBitwiseEquatable") {
                return {BodyCount, Service::IsBitwiseEquatable, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.Runtime.CompilerServices.RuntimeHelpers" && name == "GetMethodTable") {
                return {BodyCount, Service::GetMethodTable, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.Runtime.CompilerServices.MethodTable" && name == "get_IsSzArray") {
                return {BodyCount, Service::MtIsSzArray, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.Runtime.CompilerServices.MethodTable" && name == "get_ContainsGCPointers") {
                return {BodyCount, Service::MtContainsGCPointers, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.Runtime.CompilerServices.MethodTable" && name == "get_MultiDimensionalArrayRank") {
                // Dead branch for SZARRAY; bind as a service so Array.Clear verifies cleanly.
                return {BodyCount, Service::MtIsSzArray, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.Array" && name == "get_NativeLength") {
                return {BodyCount, Service::ArrayNativeLength, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.Runtime.CompilerServices.Unsafe" && name == "As") {
                return {BodyCount, Service::UnsafeAs, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.Runtime.CompilerServices.Unsafe" && name == "Add") {
                return {BodyCount, Service::UnsafeAdd, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.Runtime.CompilerServices.Unsafe" && name == "AddByteOffset") {
                return {BodyCount, Service::UnsafeAddByteOffset, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.Runtime.CompilerServices.Unsafe" && name == "BitCast") {
                return {BodyCount, Service::UnsafeBitCast, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.SpanHelpers" && name == "ClearWithReferences") {
                return {BodyCount, Service::ClearWithReferences, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.SpanHelpers" && name == "ClearWithoutReferences") {
                return {BodyCount, Service::ClearWithoutReferences, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.SpanHelpers" && name == "LastIndexOfValueType") {
                return {BodyCount, Service::LastIndexOfValueType, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.ThrowHelper" && name == "ThrowArgumentNullException") {
                return {BodyCount, Service::ThrowHelperNull, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.ThrowHelper" && name == "ThrowIndexOutOfRangeException") {
                return {BodyCount, Service::ThrowHelperIndexRange, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.ThrowHelper" && name == "ThrowArgumentOutOfRangeException") {
                return {BodyCount, Service::ThrowHelperArgRange, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.ThrowHelper" &&
                name == "ThrowStartIndexArgumentOutOfRange_ArgumentOutOfRange_IndexMustBeLess") {
                return {BodyCount, Service::ThrowHelperStartIndex, FieldTag::None, &md, &core.image, 0};
            }
            if (full == "System.ThrowHelper" &&
                name == "ThrowCountArgumentOutOfRange_ArgumentOutOfRange_Count") {
                return {BodyCount, Service::ThrowHelperCount, FieldTag::None, &md, &core.image, 0};
            }
            req(false, "unbound CoreLib MethodDef in Stack graph");
        }

        // CoreLib MemberRefs (generic interfaces/types inside CoreLib: INumberBase<int>.IsNegative,
        // IComparable<int>.CompareTo, EqualityComparer<T>.get_Default/LastIndexOf/Equals).
        std::string_view mname;
        const auto [ns, tname] = member_ref_owner_name(core, base_tok, mname);
        if (caller == BArgRangeThrowIfNeg && mname == "IsNegative" && ins.constraint) {
            const auto i32 = find_type_def(core, "System", "Int32");
            const auto* md = i32 ? find_method(core, i32, "IsNegative", [](const Method& m, const auto& s) {
                return !s.generic_arity && m.parameter_count == 1 &&
                       s.signature.children.size() == 2 && s.signature.children[1].kind == E::I4;
            }) : nullptr;
            req(md != nullptr, "missing Int32.IsNegative");
            bind_body(BInt32IsNegative, core, *md);
            return {BInt32IsNegative, Service::None, FieldTag::None, md, &core.image, 0};
        }
        if (caller == BArgRangeThrowIfLess && mname == "CompareTo" && ins.constraint) {
            const auto i32 = find_type_def(core, "System", "Int32");
            const auto* md = i32 ? find_method(core, i32, "CompareTo", [](const Method& m, const auto& s) {
                return !s.generic_arity && m.parameter_count == 1 &&
                       s.signature.children.size() == 2 && s.signature.children[1].kind == E::I4;
            }) : nullptr;
            req(md != nullptr, "missing Int32.CompareTo(int)");
            bind_body(BInt32CompareTo, core, *md);
            return {BInt32CompareTo, Service::None, FieldTag::None, md, &core.image, 0};
        }
        if (ns == "System.Collections.Generic" && tname == "EqualityComparer`1" && mname == "get_Default") {
            const auto eq = find_type_def(core, "System.Collections.Generic", "EqualityComparer`1");
            const auto* md = eq ? find_method(core, eq, "get_Default", [](const Method& m, const auto&) {
                return m.parameter_count == 0;
            }) : nullptr;
            req(md != nullptr, "missing EqualityComparer.get_Default");
            return {BodyCount, Service::EqDefault, FieldTag::None, md, &core.image, 0};
        }
        if (ns == "System.Collections.Generic" && tname == "EqualityComparer`1" && mname == "LastIndexOf") {
            if (elem == static_cast<uint8_t>(E::String)) {
                const auto eq = find_type_def(core, "System.Collections.Generic", "EqualityComparer`1");
                const auto* md = eq ? find_method(core, eq, "LastIndexOf", [](const Method& m, const auto&) {
                    return m.parameter_count == 4;
                }) : nullptr;
                req(md != nullptr, "missing EqualityComparer.LastIndexOf");
                bind_body(BEqLastIndexOf, core, *md);
                return {BEqLastIndexOf, Service::None, FieldTag::None, md, &core.image, 0};
            }
            if (elem == static_cast<uint8_t>(E::Object)) {
                const auto eq = find_type_def(core, "System.Collections.Generic", "ObjectEqualityComparer`1");
                const auto* md = eq ? find_method(core, eq, "LastIndexOf", [](const Method& m, const auto&) {
                    return m.parameter_count == 4;
                }) : nullptr;
                req(md != nullptr, "missing ObjectEqualityComparer.LastIndexOf");
                bind_body(BObjEqLastIndexOf, core, *md);
                return {BObjEqLastIndexOf, Service::None, FieldTag::None, md, &core.image, 0};
            }
            // Bitwise paths (int/long) never execute the fallback call, but validate the method exists.
            const auto eq = find_type_def(core, "System.Collections.Generic", "EqualityComparer`1");
            const auto* md = eq ? find_method(core, eq, "LastIndexOf", [](const Method& m, const auto&) {
                return m.parameter_count == 4;
            }) : nullptr;
            req(md != nullptr, "missing EqualityComparer.LastIndexOf");
            return {BodyCount, Service::EqLastIndexOfDead, FieldTag::None, md, &core.image, 0};
        }
        if (ns == "System.Collections.Generic" && tname == "EqualityComparer`1" && mname == "Equals" &&
            caller == BEqLastIndexOf && elem == static_cast<uint8_t>(E::String)) {
            const auto se = find_type_def(core, "System.Collections.Generic", "StringEqualityComparer");
            const auto* md = se ? find_method(core, se, "Equals", [](const Method& m, const auto& s) {
                return m.parameter_count == 2 && s.signature.children.size() == 3 &&
                       s.signature.children[1].kind == E::String && s.signature.children[2].kind == E::String;
            }) : nullptr;
            req(md != nullptr, "missing StringEqualityComparer.Equals");
            bind_body(BStringEqEquals, core, *md);
            return {BStringEqEquals, Service::None, FieldTag::None, md, &core.image, 0};
        }
        req(false, "unbound CoreLib MemberRef in Stack graph");
        return {};
    }

    void bind_body(Body id, const Module& mod, const Method& method) {
        using namespace linked_stack_detail;
        if (bound[id]) {
            req(methods[id] == &method, "conflicting Stack body binding");
            return;
        }
        bound[id] = true;
        methods[id] = &method;

        check_method_def(mod, method.token);
        const auto& t = mod.tables;
        req(!method.has_sections && method.il_size > 0 && method.il_size <= max_body_size &&
            !(method.impl_flags & ~0x0348u), "unsupported Stack method body");
        const auto header = mod.pe.method_body(method.rva, t.offset(6, method.token & rid_mask, 0),
                                               {t.count(1), t.count(2), t.count(27)});
        req(!header.has_sections && header.il.offset == method.il_offset && header.il.size == method.il_size &&
            header.max_stack == method.max_stack && method.max_stack <= max_stack_depth,
            "Stack method header mismatch");

        metadata::MethodSignatureReader reader(mod.pe, t);
        const auto sig = reader.read(method.token);
        const bool is_instance = (sig.signature.calling_convention & 0x20u) != 0;
        const uint32_t arg_count = static_cast<uint32_t>(method.parameter_count) + (is_instance ? 1u : 0u);
        const bool has_ret = !sig.signature.children.empty() && sig.signature.children[0].kind != E::Void;

        auto& out = self.bodies_[id];
        out.image = &mod.image;
        out.arg_count = arg_count;
        out.local_count = method.local_count;
        out.has_return = has_ret;
        out.fn.origin = &mod.image;
        out.fn.owner = mod.owners.at(method.token);
        out.fn.method = &method;
        decode(mod, out.fn);

        const auto& code = out.fn.code;
        req(!code.empty() && is_unconditional_terminator(code.back().op), "Stack IL falls off end");
        out.edges.resize(code.size());

        const bool in_col = (&mod == &col);
        for (size_t i = 0; i < code.size(); ++i) {
            const auto& ins = code[i];
            req(!ins.tail && !ins.alignment && !ins.is_volatile, "unsupported Stack IL prefix");
            if (ins.read_only) req(ins.op == 0x8fu, "readonly prefix only allowed on ldelema");
            if (ins.constraint) req(ins.op == 0x28u || ins.op == 0x6fu, "constrained prefix only on call/callvirt");

            if (is_branch_op(ins.op)) {
                req(ins.target < code.size(), "branch target out of bounds");
                continue;
            }
            switch (ins.op) {
            case 0x00: // nop
            case 0x14: case 0x15: case 0x16: case 0x17: case 0x18: case 0x19:
            case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x1f:
            case 0x20: case 0x23: case 0x25: case 0x26: case 0x2a:
            case 0x4a: case 0x50: case 0x51: // ldind.i4, ldind.ref, stind.ref
            case 0x58: case 0x59: case 0x5a: case 0x5c: // add, sub, mul, div.un
            case 0x69: case 0x6a: case 0x6c: case 0x6e: // conv.i4, conv.i8, conv.r8, conv.u8
            case 0x7a: case 0x8e: case 0xe0: // throw, ldlen, conv.u
            case 0xfe01: case 0xfe04: // ceq, clt
                break;
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: case 0x0f:
                req(ins.operand < arg_count, "Stack arg index out of range");
                break;
            case 0x06: case 0x07: case 0x08: case 0x09:
            case 0x0a: case 0x0b: case 0x0c: case 0x0d:
            case 0x11: case 0x12: case 0x13:
                req(ins.operand < method.local_count, "Stack local index out of range");
                break;
            case 0x72: { // ldstr
                auto text = read_us(mod, ins.operand);
                if (id == BSrEmptyStack || id == BSrIndexRange || id == BSrInvalidOffLen) cache_col_resource(text);
                if (id == BCoreSrNonNeg || id == BCoreSrGreaterOrEq) cache_core_resource(text);
                out.edges[i].text_index = intern_string(std::move(text));
                break;
            }
            case 0x7b: case 0x7c: case 0x7d: { // ldfld, ldflda, stfld
                if (in_col) {
                    out.edges[i].field = check_stack_field(ins.operand);
                } else {
                    req((ins.operand >> 24) == 4, "expected CoreLib FieldDef");
                    const auto fname = t.string(t.get(4, ins.operand & rid_mask, 1));
                    if (id == BArrayClear && fname == "Data") out.edges[i].field = FieldTag::RawData;
                    else if (id == BArrayClear && fname == "ComponentSize") out.edges[i].field = FieldTag::MtComponentSize;
                    else req(false, "unexpected CoreLib field access");
                }
                break;
            }
            case 0x7e: { // ldsfld (Array.Empty<T> -> EmptyArray<T>.Value)
                req(id == BArrayEmpty && self.empty_array_, "unexpected ldsfld in Stack graph");
                out.edges[i].field = FieldTag::EmptyArrayValue;
                break;
            }
            case 0x8c: case 0x8d: case 0x8f: case 0x81: case 0xa3: case 0xa4:
            case 0xfe15: case 0xfe1c: // box, newarr, ldelema, stobj, ldelem, stelem, initobj, sizeof
                req((ins.operand >> 24) == 27 || (ins.operand >> 24) == 1 || (ins.operand >> 24) == 2,
                    "invalid type operand in Stack IL");
                break;
            case 0x28: case 0x6f: case 0x73:
                out.edges[i] = resolve_call(id, mod, ins);
                break;
            default:
                req(false, "unsupported opcode in Stack<T> IL");
            }
        }

        // Static stack-height verification: catches tampered IL that corrupts stack
        // balance, underflows, overflows max_stack, or leaves mismatched branch joins.
        const auto service_delta = [](Service svc, uint32_t op, int& pops, int& pushes) {
            pops = 0; pushes = 0;
            switch (svc) {
            case Service::IsRefOrContainsRefs: case Service::IsBitwiseEquatable:
            case Service::EqDefault: case Service::ThrowHelperIndexRange:
            case Service::ThrowHelperStartIndex: case Service::ThrowHelperCount:
                pops = 0; pushes = (svc <= Service::EqDefault) ? 1 : 0; break;
            case Service::GetMethodTable: case Service::MtIsSzArray: case Service::MtContainsGCPointers:
            case Service::ArrayNativeLength: case Service::GetArrayDataRef:
            case Service::UnsafeAs: case Service::UnsafeBitCast: case Service::StringLength:
            case Service::ColSrGetResource: case Service::CoreSrGetResource:
            case Service::CtorInvalidOp: case Service::CtorArgMsg: case Service::CtorArgNullParam:
                pops = 1; pushes = 1; break;
            case Service::ThrowHelperNull:
                pops = 1; pushes = 0; break;
            case Service::ThrowHelperArgRange:
            case Service::ClearWithReferences: case Service::ClearWithoutReferences:
                pops = 2; pushes = 0; break;
            case Service::UnsafeAdd: case Service::UnsafeAddByteOffset:
            case Service::StringEqualsHelper: case Service::ObjectEquals:
                pops = 2; pushes = 1; break;
            case Service::BufferMemmove:
                pops = 3; pushes = 0; break;
            case Service::LastIndexOfValueType: case Service::CoreSrFormat2:
            case Service::CtorArgRangeParamValMsg:
                pops = 3; pushes = 1; break;
            case Service::CoreSrFormat3:
                pops = 4; pushes = 1; break;
            case Service::EqLastIndexOfDead:
                pops = 5; pushes = 1; break;
            default: break;
            }
            if (op == 0x73 && svc >= Service::CtorInvalidOp && svc <= Service::CtorArgRangeParamValMsg) {
                // newobj consumes explicit args and pushes the constructed exception object.
                pushes = 1;
            }
        };

        std::vector<int> heights(code.size(), -1);
        std::vector<size_t> worklist;
        heights[0] = 0;
        worklist.push_back(0);
        const int max_h = static_cast<int>(method.max_stack);
        while (!worklist.empty()) {
            const size_t pc = worklist.back();
            worklist.pop_back();
            int h = heights[pc];
            const auto& ins = code[pc];
            int pops = 0, pushes = 0;
            if (ins.op == 0x28 || ins.op == 0x6f || ins.op == 0x73) {
                const auto& edge = out.edges[pc];
                if (edge.service != Service::None) {
                    service_delta(edge.service, ins.op, pops, pushes);
                } else {
                    const auto& callee = self.bodies_[edge.callee];
                    pops = static_cast<int>(callee.arg_count);
                    pushes = callee.has_return ? 1 : 0;
                }
            } else {
                switch (ins.op) {
                case 0x00: break;
                case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: case 0x0f:
                case 0x06: case 0x07: case 0x08: case 0x09: case 0x11: case 0x12:
                case 0x14: case 0x15: case 0x16: case 0x17: case 0x18: case 0x19:
                case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x1f:
                case 0x20: case 0x23: case 0x72: case 0x7e: case 0xfe1c:
                    pushes = 1; break;
                case 0x25: pops = 1; pushes = 2; break;
                case 0x26: case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13:
                case 0xfe15: case 0x2c: case 0x2d: case 0x39: case 0x3a:
                    pops = 1; break;
                case 0x2b: case 0x38: break;
                case 0x2a:
                    req(h == (has_ret ? 1 : 0), "invalid Stack ret stack height");
                    continue;
                case 0x7a:
                    req(h >= 1, "invalid Stack throw stack height");
                    continue;
                case 0x2e: case 0x2f: case 0x30: case 0x31: case 0x32: case 0x33:
                case 0x34: case 0x35: case 0x36: case 0x37: case 0x3b: case 0x3c:
                case 0x3d: case 0x3e: case 0x3f: case 0x40: case 0x41: case 0x42:
                case 0x43: case 0x44: case 0x51: case 0x7d: case 0x81:
                    pops = 2; break;
                case 0x4a: case 0x50: case 0x69: case 0x6a: case 0x6c: case 0x6e:
                case 0x7b: case 0x7c: case 0x8c: case 0x8d: case 0x8e: case 0xe0:
                    pops = 1; pushes = 1; break;
                case 0x58: case 0x59: case 0x5a: case 0x5c: case 0x8f: case 0xa3:
                case 0xfe01: case 0xfe04:
                    pops = 2; pushes = 1; break;
                case 0xa4:
                    pops = 3; break;
                default: req(false, "unverified Stack opcode height");
                }
            }
            req(h >= pops, "Stack IL stack underflow");
            const int nh = h - pops + pushes;
            req(nh <= max_h, "Stack IL exceeds max_stack");
            auto visit = [&](size_t next) {
                req(next < code.size(), "Stack IL fallthrough out of range");
                if (heights[next] == -1) {
                    heights[next] = nh;
                    worklist.push_back(next);
                } else {
                    req(heights[next] == nh, "Stack IL inconsistent merge height");
                }
            };
            if (ins.op == 0x2b || ins.op == 0x38) {
                visit(ins.target);
            } else if (is_branch_op(ins.op)) {
                visit(ins.target);
                visit(pc + 1);
            } else {
                visit(pc + 1);
            }
        }
    }
};

LinkedStack::LinkedStack(const Module& collections, const Module& core, const Method& root, uint8_t element)
    : collections_(&collections.image), core_(&core.image), element_(element) {
    Binder(*this, collections, core, root, element);
}

struct LinkedStack::Runner {
    const LinkedStack& self;
    ListAddStorage* int_recv;
    SlotStorage* slot_recv;
    uint32_t ext_array;
    const Host& host;
    const interp::Options& options;
    Trace* trace;
    uint64_t steps = 0;
    uint32_t depth = 0;
    Outcome outcome{};

    // Temporary backing buffers allocated inside Resize / .ctor(int) / ToArray
    struct LocalArray {
        bool external = false;
        uint32_t external_id = 0;
        std::vector<Slot> slots;
    };
    std::vector<LocalArray> arrays_; // handle = index + 3 (0=null, 1=receiver._array, 2=ext_array)
    std::vector<std::u16string> dyn_strings_; // handle = self.strings_.size() + index + 1
    std::vector<Fault> faults_; // 1-based

    enum class ValKind : uint8_t {
        Empty, I32, I64, F64, SlotVal, StringVal, ArrayRef, StackRef,
        FieldArrayAddr, OutParamAddr, LocalAddr, ArrayElemAddr, MethodTable, Comparer, FaultObj, BoxedI32
    };

    struct Val {
        ValKind kind = ValKind::Empty;
        uint64_t u64 = 0;
        uint32_t u32 = 0;
        Slot slot{};
    };

    bool is_ref_type() const noexcept {
        using E = metadata::ElementType;
        return self.element_ == static_cast<uint8_t>(E::String) ||
               self.element_ == static_cast<uint8_t>(E::Object);
    }

    uint32_t element_size() const noexcept {
        return self.element_ == static_cast<uint8_t>(metadata::ElementType::I4) ? 4u : 8u;
    }

    uint32_t recv_size() const {
        return int_recv ? int_recv->count : slot_recv->size;
    }
    void set_recv_size(uint32_t v) {
        if (int_recv) int_recv->count = v;
        else slot_recv->size = v;
    }
    uint32_t recv_version() const {
        return int_recv ? int_recv->version : slot_recv->version;
    }
    void set_recv_version(uint32_t v) {
        if (int_recv) int_recv->version = v;
        else slot_recv->version = v;
    }

    int32_t array_len(uint32_t handle) {
        if (!handle) return -1;
        if (handle == 1) return int_recv ? static_cast<int32_t>(int_recv->data.size())
                                         : static_cast<int32_t>(slot_recv->data.size());
        if (handle == 2) return host.array_length(ext_array);
        const auto& a = arrays_.at(handle - 3);
        return a.external ? host.array_length(a.external_id) : static_cast<int32_t>(a.slots.size());
    }

    Slot array_get(uint32_t handle, int32_t idx) {
        if (handle == 1) {
            if (int_recv) {
                Slot s{};
                s.bits = static_cast<uint32_t>(int_recv->data.at(static_cast<size_t>(idx)));
                s.kind = static_cast<uint32_t>(Kind::I32);
                return s;
            }
            return slot_recv->data.at(static_cast<size_t>(idx));
        }
        const auto& a = arrays_.at(handle - 3);
        return a.slots.at(static_cast<size_t>(idx));
    }

    void array_set(uint32_t handle, int32_t idx, Slot v) {
        if (handle == 1) {
            if (int_recv) int_recv->data.at(static_cast<size_t>(idx)) = linked_stack_detail::to_i32(static_cast<uint32_t>(v.bits));
            else slot_recv->data.at(static_cast<size_t>(idx)) = v;
            return;
        }
        if (handle == 2) {
            host.set_array_element(ext_array, idx, v);
            return;
        }
        auto& a = arrays_.at(handle - 3);
        if (a.external) host.set_array_element(a.external_id, idx, v);
        else a.slots.at(static_cast<size_t>(idx)) = v;
    }

    bool alloc_backing_array(int32_t len, bool for_external_result, uint32_t& out_handle,
                             const Bound& frame, uint32_t il) {
        if (len < 0) {
            fail(frame, il, 6, "System.OverflowException");
            return false;
        }
        if (for_external_result) {
            const uint32_t ext_id = host.new_array(len);
            arrays_.push_back({true, ext_id, {}});
            out_handle = static_cast<uint32_t>(arrays_.size() + 2);
            return true;
        }
        const uint32_t limit = int_recv ? int_recv->item_limit : slot_recv->item_limit;
        const uint32_t cur_alloc = int_recv ? int_recv->allocated : slot_recv->allocated;
        const uint32_t cur_cap = int_recv ? int_recv->capacity : static_cast<uint32_t>(slot_recv->data.size());
        const uint32_t req_len = static_cast<uint32_t>(len);
        if (req_len > limit || req_len > limit - cur_alloc + cur_cap) {
            fail(frame, il, 7, "stack capacity limit");
            return false;
        }
        LocalArray a;
        a.slots.resize(req_len);
        arrays_.push_back(std::move(a));
        out_handle = static_cast<uint32_t>(arrays_.size() + 2);
        return true;
    }

    void commit_receiver_array(uint32_t handle) {
        if (handle == 1) return;
        std::vector<Slot> incoming;
        if (handle >= 3) {
            auto& a = arrays_.at(handle - 3);
            if (!a.external) incoming = std::move(a.slots);
            // If external (e.g., Array.Empty<T>()), length is 0 so incoming stays empty.
        }
        const uint32_t next_cap = static_cast<uint32_t>(incoming.size());
        if (int_recv) {
            const uint32_t old_cap = int_recv->capacity;
            int_recv->data.resize(next_cap);
            for (uint32_t i = 0; i < next_cap; ++i)
                int_recv->data[i] = linked_stack_detail::to_i32(static_cast<uint32_t>(incoming[i].bits));
            int_recv->capacity = next_cap;
            int_recv->allocated = int_recv->allocated - old_cap + next_cap;
            int_recv->array_key = 0;
        } else {
            const uint32_t old_cap = static_cast<uint32_t>(slot_recv->data.size());
            slot_recv->data = std::move(incoming);
            slot_recv->allocated = slot_recv->allocated - old_cap + next_cap;
        }
    }

    const std::u16string& text_of(uint32_t id) const {
        if (!id) {
            static const std::u16string empty;
            return empty;
        }
        if (id <= self.strings_.size()) return self.strings_[id - 1];
        return dyn_strings_.at(id - self.strings_.size() - 1);
    }

    uint32_t make_text(std::u16string s) {
        dyn_strings_.push_back(std::move(s));
        return static_cast<uint32_t>(self.strings_.size() + dyn_strings_.size());
    }

    std::u16string lookup_resource(bool is_core, const std::u16string& key) const {
        const auto& table = is_core ? self.core_resources_ : self.col_resources_;
        for (const auto& kv : table) if (kv.first == key) return kv.second;
        return key;
    }

    void fail(const Bound& frame, uint32_t il, uint32_t status, const char* reason) {
        outcome.status.status = status;
        outcome.status.method = frame.fn.method;
        outcome.status.il_offset = il;
        outcome.status.image = frame.image;
        outcome.status.reason = reason;
    }

    bool raise_fault(const Bound& frame, uint32_t il, Fault f) {
        f.active = true;
        outcome.fault = std::move(f);
        fail(frame, il, 6, outcome.fault.type);
        if (trace) trace->record(frame.image, frame.fn.method, il, 0, frame.image, frame.fn.method, "throw");
        return false;
    }

    Val slot_to_val(Slot s) const {
        using E = metadata::ElementType;
        if (self.element_ == static_cast<uint8_t>(E::I4)) return {ValKind::I32, s.bits & 0xffffffffu, 0, s};
        if (self.element_ == static_cast<uint8_t>(E::I8)) return {ValKind::I64, s.bits, 0, s};
        return {ValKind::SlotVal, s.bits, 0, s};
    }

    Slot val_to_slot(const Val& v) const {
        using E = metadata::ElementType;
        if (self.element_ == static_cast<uint8_t>(E::I4))
            return {v.u64 & 0xffffffffu, static_cast<uint32_t>(Kind::I32), 0, 0, 0};
        if (self.element_ == static_cast<uint8_t>(E::I8))
            return {v.u64, static_cast<uint32_t>(Kind::I64), 0, 0, 0};
        if (v.kind == ValKind::SlotVal) return v.slot;
        return {};
    }

    bool exec_service(const Bound& frame, const Instruction& ins, const Edge& edge,
                      std::vector<Val>& st, bool& threw) {
        threw = false;
        if (trace) {
            trace->record(frame.image, frame.fn.method, ins.il, ins.operand,
                          edge.image, edge.method, "service");
        }
        auto pop = [&]() -> Val {
            if (st.empty()) throw StorageError{3, "Stack IL evaluation underflow"};
            Val v = st.back();
            st.pop_back();
            return v;
        };
        switch (edge.service) {
        case Service::IsRefOrContainsRefs:
            st.push_back({ValKind::I32, is_ref_type() ? 1u : 0u, 0, {}});
            return true;
        case Service::IsBitwiseEquatable:
            st.push_back({ValKind::I32, is_ref_type() ? 0u : 1u, 0, {}});
            return true;
        case Service::GetMethodTable:
            (void)pop(); // array
            st.push_back({ValKind::MethodTable, element_size(), is_ref_type() ? 1u : 0u, {}});
            return true;
        case Service::MtIsSzArray:
            (void)pop();
            st.push_back({ValKind::I32, 1u, 0, {}});
            return true;
        case Service::MtContainsGCPointers: {
            const auto mt = pop();
            st.push_back({ValKind::I32, mt.u32, 0, {}});
            return true;
        }
        case Service::ArrayNativeLength: {
            const auto arr = pop();
            st.push_back({ValKind::I64, static_cast<uint64_t>(array_len(arr.u32)), 0, {}});
            return true;
        }
        case Service::GetArrayDataRef: {
            const auto arr = pop();
            st.push_back({ValKind::ArrayElemAddr, 0, arr.u32, {}});
            return true;
        }
        case Service::UnsafeAs:
            return true; // top of stack keeps array handle & offset
        case Service::UnsafeAdd: {
            const auto delta = static_cast<int32_t>(pop().u64);
            auto ref = pop();
            ref.u64 = static_cast<uint64_t>(static_cast<int64_t>(ref.u64) + delta);
            st.push_back(ref);
            return true;
        }
        case Service::UnsafeAddByteOffset: {
            const auto byte_off = pop().u64;
            auto ref = pop();
            ref.u64 += byte_off; // byte offset for Array.Clear
            st.push_back(ref);
            return true;
        }
        case Service::UnsafeBitCast:
            return true;
        case Service::BufferMemmove: {
            const auto count = pop().u64;
            const auto src = pop();
            const auto dst = pop();
            for (uint64_t i = 0; i < count; ++i) {
                const auto v = array_get(src.u32, static_cast<int32_t>(src.u64 + i));
                array_set(dst.u32, static_cast<int32_t>(dst.u64 + i), v);
            }
            return true;
        }
        case Service::ClearWithReferences: {
            const auto ref_count = pop().u64;
            const auto ptr = pop(); // byte offset in ptr.u64, array handle in ptr.u32
            const auto start_idx = static_cast<int32_t>(ptr.u64 / 8u);
            for (uint64_t i = 0; i < ref_count; ++i) {
                array_set(ptr.u32, start_idx + static_cast<int32_t>(i), Slot{});
            }
            return true;
        }
        case Service::ClearWithoutReferences: {
            const auto byte_count = pop().u64;
            const auto ptr = pop();
            const auto stride = element_size();
            const auto start_idx = static_cast<int32_t>(ptr.u64 / stride);
            const auto elem_count = byte_count / stride;
            for (uint64_t i = 0; i < elem_count; ++i) {
                array_set(ptr.u32, start_idx + static_cast<int32_t>(i), Slot{});
            }
            return true;
        }
        case Service::LastIndexOfValueType: {
            const auto len = linked_stack_detail::to_i32(static_cast<uint32_t>(pop().u64));
            const auto needle = pop();
            const auto base = pop();
            int32_t found = -1;
            const uint64_t want = self.element_ == static_cast<uint8_t>(metadata::ElementType::I4)
                ? (needle.u64 & 0xffffffffu) : needle.u64;
            for (int32_t i = len - 1; i >= 0; --i) {
                const auto elem = array_get(base.u32, static_cast<int32_t>(base.u64) + i);
                const uint64_t cur = self.element_ == static_cast<uint8_t>(metadata::ElementType::I4)
                    ? (elem.bits & 0xffffffffu) : elem.bits;
                if (cur == want) {
                    found = i;
                    break;
                }
            }
            st.push_back({ValKind::I32, static_cast<uint32_t>(found), 0, {}});
            return true;
        }
        case Service::EqDefault:
            st.push_back({ValKind::Comparer, 1u, 0, {}});
            return true;
        case Service::StringLength: {
            const auto s = pop();
            st.push_back({ValKind::I32, static_cast<uint32_t>(host.string_length(static_cast<uint32_t>(s.slot.bits))), 0, {}});
            return true;
        }
        case Service::StringEqualsHelper: {
            const auto b = pop();
            const auto a = pop();
            const bool eq = host.string_equals(static_cast<uint32_t>(a.slot.bits), static_cast<uint32_t>(b.slot.bits));
            st.push_back({ValKind::I32, eq ? 1u : 0u, 0, {}});
            return true;
        }
        case Service::ObjectEquals: {
            const auto rhs = pop();
            const auto lhs_addr = pop();
            const auto lhs = lhs_addr.kind == ValKind::ArrayElemAddr
                ? array_get(lhs_addr.u32, static_cast<int32_t>(lhs_addr.u64))
                : val_to_slot(lhs_addr);
            const bool eq = host.object_equals(lhs, val_to_slot(rhs));
            st.push_back({ValKind::I32, eq ? 1u : 0u, 0, {}});
            return true;
        }
        case Service::ColSrGetResource: {
            const auto key = pop();
            const auto id = make_text(lookup_resource(false, text_of(key.u32)));
            st.push_back({ValKind::StringVal, 0, id, {}});
            return true;
        }
        case Service::CoreSrGetResource: {
            const auto key = pop();
            const auto id = make_text(lookup_resource(true, text_of(key.u32)));
            st.push_back({ValKind::StringVal, 0, id, {}});
            return true;
        }
        case Service::CoreSrFormat2: {
            const auto a1 = pop();
            const auto a0 = pop();
            const auto fmt = pop();
            std::u16string args[2] = {
                a0.kind == ValKind::StringVal ? text_of(a0.u32) : linked_stack_detail::format_i32(linked_stack_detail::to_i32(static_cast<uint32_t>(a0.u64))),
                a1.kind == ValKind::StringVal ? text_of(a1.u32) : linked_stack_detail::format_i32(linked_stack_detail::to_i32(static_cast<uint32_t>(a1.u64)))
            };
            const auto id = make_text(linked_stack_detail::sr_format(text_of(fmt.u32), args, 2));
            st.push_back({ValKind::StringVal, 0, id, {}});
            return true;
        }
        case Service::CoreSrFormat3: {
            const auto a2 = pop();
            const auto a1 = pop();
            const auto a0 = pop();
            const auto fmt = pop();
            std::u16string args[3] = {
                a0.kind == ValKind::StringVal ? text_of(a0.u32) : linked_stack_detail::format_i32(linked_stack_detail::to_i32(static_cast<uint32_t>(a0.u64))),
                a1.kind == ValKind::StringVal ? text_of(a1.u32) : linked_stack_detail::format_i32(linked_stack_detail::to_i32(static_cast<uint32_t>(a1.u64))),
                a2.kind == ValKind::StringVal ? text_of(a2.u32) : linked_stack_detail::format_i32(linked_stack_detail::to_i32(static_cast<uint32_t>(a2.u64)))
            };
            const auto id = make_text(linked_stack_detail::sr_format(text_of(fmt.u32), args, 3));
            st.push_back({ValKind::StringVal, 0, id, {}});
            return true;
        }
        case Service::CtorInvalidOp: {
            const auto msg = pop();
            Fault f{true, "System.InvalidOperationException", {}, text_of(msg.u32), false, 0};
            faults_.push_back(std::move(f));
            st.push_back({ValKind::FaultObj, 0, static_cast<uint32_t>(faults_.size()), {}});
            return true;
        }
        case Service::CtorArgMsg: {
            const auto msg = pop();
            Fault f{true, "System.ArgumentException", {}, text_of(msg.u32), false, 0};
            faults_.push_back(std::move(f));
            st.push_back({ValKind::FaultObj, 0, static_cast<uint32_t>(faults_.size()), {}});
            return true;
        }
        case Service::CtorArgNullParam: {
            const auto param = pop();
            Fault f{true, "System.ArgumentNullException", text_of(param.u32), {}, false, 0};
            faults_.push_back(std::move(f));
            st.push_back({ValKind::FaultObj, 0, static_cast<uint32_t>(faults_.size()), {}});
            return true;
        }
        case Service::CtorArgRangeParamValMsg: {
            const auto msg = pop();
            const auto actual = pop();
            const auto param = pop();
            Fault f{true, "System.ArgumentOutOfRangeException", text_of(param.u32), text_of(msg.u32),
                    true, linked_stack_detail::to_i32(static_cast<uint32_t>(actual.u64))};
            faults_.push_back(std::move(f));
            st.push_back({ValKind::FaultObj, 0, static_cast<uint32_t>(faults_.size()), {}});
            return true;
        }
        case Service::ThrowHelperNull:
            (void)pop();
            threw = true;
            return raise_fault(frame, ins.il, {true, "System.ArgumentNullException", {}, {}, false, 0});
        case Service::ThrowHelperIndexRange:
            threw = true;
            return raise_fault(frame, ins.il, {true, "System.IndexOutOfRangeException", {}, {}, false, 0});
        case Service::ThrowHelperArgRange:
            (void)pop();
            (void)pop();
            threw = true;
            return raise_fault(frame, ins.il, {true, "System.ArgumentOutOfRangeException", {}, {}, false, 0});
        case Service::ThrowHelperStartIndex:
        case Service::ThrowHelperCount:
            threw = true;
            return raise_fault(frame, ins.il, {true, "System.ArgumentOutOfRangeException", {}, {}, false, 0});
        default:
            fail(frame, ins.il, 3, "invalid Stack service");
            return false;
        }
    }

    bool exec_body(Body id, const std::vector<Val>& args, Val& ret_out) {
        const auto& frame = self.bodies_[id];
        if (depth >= options.max_depth) {
            fail(frame, 0, 7, "call depth limit");
            return false;
        }
        ++depth;
        struct Guard { uint32_t& d; ~Guard() { --d; } } guard{depth};

        std::vector<Val> locals(frame.local_count);
        std::vector<Val> st;
        st.reserve(16);

        const auto& code = frame.fn.code;
        size_t pc = 0;

        auto pop = [&]() -> Val {
            if (st.empty()) throw StorageError{3, "Stack IL evaluation underflow"};
            Val v = st.back();
            st.pop_back();
            return v;
        };

        auto is_truthy = [](const Val& v) -> bool {
            if (v.kind == ValKind::ArrayRef) return v.u32 != 0;
            if (v.kind == ValKind::StackRef) return v.u32 != 0;
            if (v.kind == ValKind::SlotVal) return v.slot.bits != 0;
            if (v.kind == ValKind::StringVal) return v.u32 != 0;
            return v.u64 != 0;
        };

        while (pc < code.size()) {
            const auto& ins = code[pc];
            if (steps >= options.budget) {
                fail(frame, ins.il, 7, "instruction limit");
                return false;
            }
            ++steps;
            const auto& edge = frame.edges[pc];

            switch (ins.op) {
            case 0x00: ++pc; break; // nop
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e:
                st.push_back(args.at(ins.operand));
                ++pc;
                break;
            case 0x0f: // ldarga.s (used by ThrowIfLessThan for Int32.CompareTo)
                st.push_back({ValKind::LocalAddr, 1u, ins.operand, {}}); // u64=1 marks arg address
                ++pc;
                break;
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x11:
                st.push_back(locals.at(ins.operand));
                ++pc;
                break;
            case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13:
                locals.at(ins.operand) = pop();
                ++pc;
                break;
            case 0x12: // ldloca.s
                st.push_back({ValKind::LocalAddr, 0u, ins.operand, {}});
                ++pc;
                break;
            case 0x14: // ldnull
                st.push_back({ValKind::SlotVal, 0, 0, {}});
                ++pc;
                break;
            case 0x15: st.push_back({ValKind::I32, 0xffffffffu, 0, {}}); ++pc; break;
            case 0x16: st.push_back({ValKind::I32, 0u, 0, {}}); ++pc; break;
            case 0x17: st.push_back({ValKind::I32, 1u, 0, {}}); ++pc; break;
            case 0x18: st.push_back({ValKind::I32, 2u, 0, {}}); ++pc; break;
            case 0x19: st.push_back({ValKind::I32, 3u, 0, {}}); ++pc; break;
            case 0x1a: st.push_back({ValKind::I32, 4u, 0, {}}); ++pc; break;
            case 0x1b: st.push_back({ValKind::I32, 5u, 0, {}}); ++pc; break;
            case 0x1c: st.push_back({ValKind::I32, 6u, 0, {}}); ++pc; break;
            case 0x1d: st.push_back({ValKind::I32, 7u, 0, {}}); ++pc; break;
            case 0x1e: st.push_back({ValKind::I32, 8u, 0, {}}); ++pc; break;
            case 0x1f: case 0x20:
                st.push_back({ValKind::I32, ins.operand, 0, {}});
                ++pc;
                break;
            case 0x23: // ldc.r8
                st.push_back({ValKind::F64, ins.wide, 0, {}});
                ++pc;
                break;
            case 0x25: // dup
                st.push_back(st.back());
                ++pc;
                break;
            case 0x26: // pop
                st.pop_back();
                ++pc;
                break;
            case 0x2a: // ret
                if (frame.has_return) ret_out = pop();
                return true;
            case 0x2b: case 0x38: // br
                pc = ins.target;
                break;
            case 0x2c: case 0x39: // brfalse
                pc = !is_truthy(pop()) ? ins.target : pc + 1;
                break;
            case 0x2d: case 0x3a: // brtrue
                pc = is_truthy(pop()) ? ins.target : pc + 1;
                break;
            case 0x2e: case 0x3b: { // beq
                const auto b = pop();
                const auto a = pop();
                bool eq = false;
                if (a.kind == ValKind::SlotVal || b.kind == ValKind::SlotVal) eq = (a.slot.bits == b.slot.bits);
                else if (a.kind == ValKind::I64 || b.kind == ValKind::I64) eq = (a.u64 == b.u64);
                else eq = (static_cast<uint32_t>(a.u64) == static_cast<uint32_t>(b.u64));
                pc = eq ? ins.target : pc + 1;
                break;
            }
            case 0x33: case 0x40: { // bne.un
                const auto b = pop();
                const auto a = pop();
                bool ne = false;
                if (a.kind == ValKind::SlotVal || b.kind == ValKind::SlotVal) ne = (a.slot.bits != b.slot.bits);
                else if (a.kind == ValKind::I64 || b.kind == ValKind::I64) ne = (a.u64 != b.u64);
                else ne = (static_cast<uint32_t>(a.u64) != static_cast<uint32_t>(b.u64));
                pc = ne ? ins.target : pc + 1;
                break;
            }
            case 0x2f: case 0x3c: { // bge (signed)
                const auto b = pop();
                const auto a = pop();
                const bool take = (a.kind == ValKind::I64 || b.kind == ValKind::I64)
                    ? (static_cast<int64_t>(a.u64) >= static_cast<int64_t>(b.u64))
                    : (linked_stack_detail::to_i32(static_cast<uint32_t>(a.u64)) >= linked_stack_detail::to_i32(static_cast<uint32_t>(b.u64)));
                pc = take ? ins.target : pc + 1;
                break;
            }
            case 0x30: case 0x3d: { // bgt (signed)
                const auto b = pop();
                const auto a = pop();
                const bool take = (a.kind == ValKind::I64 || b.kind == ValKind::I64)
                    ? (static_cast<int64_t>(a.u64) > static_cast<int64_t>(b.u64))
                    : (linked_stack_detail::to_i32(static_cast<uint32_t>(a.u64)) > linked_stack_detail::to_i32(static_cast<uint32_t>(b.u64)));
                pc = take ? ins.target : pc + 1;
                break;
            }
            case 0x31: case 0x3e: { // ble (signed)
                const auto b = pop();
                const auto a = pop();
                const bool take = (a.kind == ValKind::I64 || b.kind == ValKind::I64)
                    ? (static_cast<int64_t>(a.u64) <= static_cast<int64_t>(b.u64))
                    : (linked_stack_detail::to_i32(static_cast<uint32_t>(a.u64)) <= linked_stack_detail::to_i32(static_cast<uint32_t>(b.u64)));
                pc = take ? ins.target : pc + 1;
                break;
            }
            case 0x32: case 0x3f: { // blt (signed)
                const auto b = pop();
                const auto a = pop();
                const bool take = (a.kind == ValKind::I64 || b.kind == ValKind::I64)
                    ? (static_cast<int64_t>(a.u64) < static_cast<int64_t>(b.u64))
                    : (linked_stack_detail::to_i32(static_cast<uint32_t>(a.u64)) < linked_stack_detail::to_i32(static_cast<uint32_t>(b.u64)));
                pc = take ? ins.target : pc + 1;
                break;
            }
            case 0x34: case 0x41: { // bge.un
                const auto b = pop();
                const auto a = pop();
                const bool take = (a.kind == ValKind::I64 || b.kind == ValKind::I64)
                    ? (a.u64 >= b.u64)
                    : (static_cast<uint32_t>(a.u64) >= static_cast<uint32_t>(b.u64));
                pc = take ? ins.target : pc + 1;
                break;
            }
            case 0x35: case 0x42: { // bgt.un
                const auto b = pop();
                const auto a = pop();
                const bool take = (a.kind == ValKind::I64 || b.kind == ValKind::I64)
                    ? (a.u64 > b.u64)
                    : (static_cast<uint32_t>(a.u64) > static_cast<uint32_t>(b.u64));
                pc = take ? ins.target : pc + 1;
                break;
            }
            case 0x36: case 0x43: { // ble.un
                const auto b = pop();
                const auto a = pop();
                const bool take = (a.kind == ValKind::I64 || b.kind == ValKind::I64)
                    ? (a.u64 <= b.u64)
                    : (static_cast<uint32_t>(a.u64) <= static_cast<uint32_t>(b.u64));
                pc = take ? ins.target : pc + 1;
                break;
            }
            case 0x37: case 0x44: { // blt.un
                const auto b = pop();
                const auto a = pop();
                const bool take = (a.kind == ValKind::I64 || b.kind == ValKind::I64)
                    ? (a.u64 < b.u64)
                    : (static_cast<uint32_t>(a.u64) < static_cast<uint32_t>(b.u64));
                pc = take ? ins.target : pc + 1;
                break;
            }
            case 0x4a: { // ldind.i4 (used in Int32.CompareTo on arg0 address)
                const auto addr = pop();
                if (addr.kind == ValKind::LocalAddr && addr.u64 == 1u) {
                    st.push_back(args.at(addr.u32));
                } else if (addr.kind == ValKind::LocalAddr) {
                    st.push_back(locals.at(addr.u32));
                } else {
                    st.push_back({ValKind::I32, addr.u64 & 0xffffffffu, 0, {}});
                }
                ++pc;
                break;
            }
            case 0x50: { // ldind.ref (used in Array.Resize on ref _array)
                const auto addr = pop();
                if (addr.kind == ValKind::FieldArrayAddr) {
                    st.push_back({ValKind::ArrayRef, 0, 1u, {}});
                } else {
                    fail(frame, ins.il, 3, "invalid ldind.ref address");
                    return false;
                }
                ++pc;
                break;
            }
            case 0x51: { // stind.ref (used in Array.Resize on ref _array)
                const auto val = pop();
                const auto addr = pop();
                if (addr.kind == ValKind::FieldArrayAddr && val.kind == ValKind::ArrayRef) {
                    commit_receiver_array(val.u32);
                } else {
                    fail(frame, ins.il, 3, "invalid stind.ref");
                    return false;
                }
                ++pc;
                break;
            }
            case 0x58: { // add
                const auto b = pop();
                const auto a = pop();
                if (a.kind == ValKind::I64 || b.kind == ValKind::I64)
                    st.push_back({ValKind::I64, a.u64 + b.u64, 0, {}});
                else
                    st.push_back({ValKind::I32, (static_cast<uint32_t>(a.u64) + static_cast<uint32_t>(b.u64)), 0, {}});
                ++pc;
                break;
            }
            case 0x59: { // sub
                const auto b = pop();
                const auto a = pop();
                if (a.kind == ValKind::I64 || b.kind == ValKind::I64)
                    st.push_back({ValKind::I64, a.u64 - b.u64, 0, {}});
                else
                    st.push_back({ValKind::I32, (static_cast<uint32_t>(a.u64) - static_cast<uint32_t>(b.u64)), 0, {}});
                ++pc;
                break;
            }
            case 0x5a: { // mul
                const auto b = pop();
                const auto a = pop();
                if (a.kind == ValKind::F64 || b.kind == ValKind::F64) {
                    double da = 0.0, db = 0.0;
                    std::memcpy(&da, &a.u64, sizeof(double));
                    std::memcpy(&db, &b.u64, sizeof(double));
                    const double prod = da * db;
                    uint64_t bits = 0;
                    std::memcpy(&bits, &prod, sizeof(double));
                    st.push_back({ValKind::F64, bits, 0, {}});
                } else if (a.kind == ValKind::I64 || b.kind == ValKind::I64) {
                    st.push_back({ValKind::I64, a.u64 * b.u64, 0, {}});
                } else {
                    st.push_back({ValKind::I32, static_cast<uint32_t>(a.u64) * static_cast<uint32_t>(b.u64), 0, {}});
                }
                ++pc;
                break;
            }
            case 0x5c: { // div.un
                const auto b = pop();
                const auto a = pop();
                if (!b.u64) return raise_fault(frame, ins.il, {true, "System.DivideByZeroException", {}, {}, false, 0});
                if (a.kind == ValKind::I64 || b.kind == ValKind::I64)
                    st.push_back({ValKind::I64, a.u64 / b.u64, 0, {}});
                else
                    st.push_back({ValKind::I32, static_cast<uint32_t>(a.u64) / static_cast<uint32_t>(b.u64), 0, {}});
                ++pc;
                break;
            }
            case 0x69: { // conv.i4
                const auto v = pop();
                if (v.kind == ValKind::F64) {
                    double d = 0.0;
                    std::memcpy(&d, &v.u64, sizeof(double));
                    st.push_back({ValKind::I32, static_cast<uint32_t>(static_cast<int32_t>(d)), 0, {}});
                } else {
                    st.push_back({ValKind::I32, static_cast<uint32_t>(v.u64), 0, {}});
                }
                ++pc;
                break;
            }
            case 0x6a: { // conv.i8 (sign-extend int32 to int64)
                const auto v = pop();
                const int64_t s64 = v.kind == ValKind::I64
                    ? static_cast<int64_t>(v.u64)
                    : static_cast<int64_t>(linked_stack_detail::to_i32(static_cast<uint32_t>(v.u64)));
                st.push_back({ValKind::I64, static_cast<uint64_t>(s64), 0, {}});
                ++pc;
                break;
            }
            case 0x6c: { // conv.r8
                const auto v = pop();
                const double d = v.kind == ValKind::I64
                    ? static_cast<double>(static_cast<int64_t>(v.u64))
                    : static_cast<double>(linked_stack_detail::to_i32(static_cast<uint32_t>(v.u64)));
                uint64_t bits = 0;
                std::memcpy(&bits, &d, sizeof(double));
                st.push_back({ValKind::F64, bits, 0, {}});
                ++pc;
                break;
            }
            case 0x6e: // conv.u8 (ECMA-335: zero-extend int32 -> uint64)
            case 0xe0: { // conv.u (64-bit nuint: zero-extend int32 -> uint64)
                const auto v = pop();
                const uint64_t u64 = v.kind == ValKind::I64 ? v.u64 : static_cast<uint64_t>(static_cast<uint32_t>(v.u64));
                st.push_back({ValKind::I64, u64, 0, {}});
                ++pc;
                break;
            }
            case 0x72: // ldstr
                st.push_back({ValKind::StringVal, 0, edge.text_index, {}});
                ++pc;
                break;
            case 0x7a: { // throw
                const auto obj = pop();
                if (obj.kind != ValKind::FaultObj || !obj.u32 || obj.u32 > faults_.size()) {
                    fail(frame, ins.il, 3, "invalid thrown object");
                    return false;
                }
                return raise_fault(frame, ins.il, faults_[obj.u32 - 1]);
            }
            case 0x7b: { // ldfld
                const auto recv = pop();
                if (edge.field == FieldTag::MtComponentSize) {
                    st.push_back({ValKind::I32, static_cast<uint32_t>(recv.u64), 0, {}});
                    ++pc;
                    break;
                }
                if (recv.kind != ValKind::StackRef || !recv.u32) {
                    return raise_fault(frame, ins.il, {true, "System.NullReferenceException", {}, {}, false, 0});
                }
                if (edge.field == FieldTag::Array) st.push_back({ValKind::ArrayRef, 0, 1u, {}});
                else if (edge.field == FieldTag::Size) st.push_back({ValKind::I32, recv_size(), 0, {}});
                else if (edge.field == FieldTag::Version) st.push_back({ValKind::I32, recv_version(), 0, {}});
                else { fail(frame, ins.il, 3, "unknown ldfld"); return false; }
                ++pc;
                break;
            }
            case 0x7c: { // ldflda
                const auto recv = pop();
                if (edge.field == FieldTag::RawData) {
                    st.push_back({ValKind::ArrayElemAddr, 0, recv.u32, {}});
                    ++pc;
                    break;
                }
                if (recv.kind != ValKind::StackRef || !recv.u32) {
                    return raise_fault(frame, ins.il, {true, "System.NullReferenceException", {}, {}, false, 0});
                }
                if (edge.field == FieldTag::Array) {
                    st.push_back({ValKind::FieldArrayAddr, 0, 1u, {}});
                } else {
                    fail(frame, ins.il, 3, "unsupported ldflda");
                    return false;
                }
                ++pc;
                break;
            }
            case 0x7d: { // stfld
                const auto val = pop();
                const auto recv = pop();
                if (recv.kind != ValKind::StackRef || !recv.u32) {
                    return raise_fault(frame, ins.il, {true, "System.NullReferenceException", {}, {}, false, 0});
                }
                if (edge.field == FieldTag::Array) commit_receiver_array(val.u32);
                else if (edge.field == FieldTag::Size) set_recv_size(static_cast<uint32_t>(val.u64));
                else if (edge.field == FieldTag::Version) set_recv_version(static_cast<uint32_t>(val.u64));
                else { fail(frame, ins.il, 3, "unknown stfld"); return false; }
                ++pc;
                break;
            }
            case 0x7e: { // ldsfld (Array.Empty<T> -> EmptyArray<T>.Value)
                uint64_t avail = options.budget - steps;
                const uint32_t empty_id = host.empty_array(
                    *self.empty_array_, trace, avail, depth, *frame.fn.method, ins.il);
                steps = options.budget - avail;
                arrays_.push_back({true, empty_id, {}});
                st.push_back({ValKind::ArrayRef, 0, static_cast<uint32_t>(arrays_.size() + 2), {}});
                ++pc;
                break;
            }
            case 0x81: { // stobj (TryPeek / TryPop writing out T)
                const auto val = pop();
                const auto addr = pop();
                if (addr.kind == ValKind::OutParamAddr) {
                    outcome.out_value = val_to_slot(val);
                    outcome.out_written = true;
                } else if (addr.kind == ValKind::LocalAddr && addr.u64 == 0u) {
                    locals.at(addr.u32) = val;
                } else {
                    fail(frame, ins.il, 3, "invalid stobj destination");
                    return false;
                }
                ++pc;
                break;
            }
            case 0x8c: { // box (Int32 in exceptions, or !0 in ObjectEqualityComparer)
                auto v = pop();
                if (v.kind == ValKind::I32) v.kind = ValKind::BoxedI32;
                st.push_back(v);
                ++pc;
                break;
            }
            case 0x8d: { // newarr
                const auto len = linked_stack_detail::to_i32(static_cast<uint32_t>(pop().u64));
                uint32_t handle = 0;
                const bool external_result = (id == BToArray);
                if (!alloc_backing_array(len, external_result, handle, frame, ins.il)) return false;
                st.push_back({ValKind::ArrayRef, 0, handle, {}});
                ++pc;
                break;
            }
            case 0x8e: { // ldlen
                const auto arr = pop();
                if (arr.kind != ValKind::ArrayRef || !arr.u32) {
                    return raise_fault(frame, ins.il, {true, "System.NullReferenceException", {}, {}, false, 0});
                }
                st.push_back({ValKind::I64, static_cast<uint64_t>(array_len(arr.u32)), 0, {}});
                ++pc;
                break;
            }
            case 0x8f: { // ldelema
                const auto idx = linked_stack_detail::to_i32(static_cast<uint32_t>(pop().u64));
                const auto arr = pop();
                st.push_back({ValKind::ArrayElemAddr, static_cast<uint64_t>(idx), arr.u32, {}});
                ++pc;
                break;
            }
            case 0xa3: { // ldelem
                const auto idx = linked_stack_detail::to_i32(static_cast<uint32_t>(pop().u64));
                const auto arr = pop();
                if (arr.kind != ValKind::ArrayRef || !arr.u32)
                    return raise_fault(frame, ins.il, {true, "System.NullReferenceException", {}, {}, false, 0});
                if (idx < 0 || idx >= array_len(arr.u32))
                    return raise_fault(frame, ins.il, {true, "System.IndexOutOfRangeException", {}, {}, false, 0});
                st.push_back(slot_to_val(array_get(arr.u32, idx)));
                ++pc;
                break;
            }
            case 0xa4: { // stelem
                const auto val = pop();
                const auto idx = linked_stack_detail::to_i32(static_cast<uint32_t>(pop().u64));
                const auto arr = pop();
                if (arr.kind != ValKind::ArrayRef || !arr.u32)
                    return raise_fault(frame, ins.il, {true, "System.NullReferenceException", {}, {}, false, 0});
                if (idx < 0 || idx >= array_len(arr.u32))
                    return raise_fault(frame, ins.il, {true, "System.IndexOutOfRangeException", {}, {}, false, 0});
                array_set(arr.u32, idx, val_to_slot(val));
                ++pc;
                break;
            }
            case 0xfe01: { // ceq
                const auto b = pop();
                const auto a = pop();
                bool eq = false;
                if (a.kind == ValKind::SlotVal || b.kind == ValKind::SlotVal) eq = (a.slot.bits == b.slot.bits);
                else if (a.kind == ValKind::I64 || b.kind == ValKind::I64) eq = (a.u64 == b.u64);
                else eq = (static_cast<uint32_t>(a.u64) == static_cast<uint32_t>(b.u64));
                st.push_back({ValKind::I32, eq ? 1u : 0u, 0, {}});
                ++pc;
                break;
            }
            case 0xfe04: { // clt (signed)
                const auto b = pop();
                const auto a = pop();
                const bool lt = (a.kind == ValKind::I64 || b.kind == ValKind::I64)
                    ? (static_cast<int64_t>(a.u64) < static_cast<int64_t>(b.u64))
                    : (linked_stack_detail::to_i32(static_cast<uint32_t>(a.u64)) < linked_stack_detail::to_i32(static_cast<uint32_t>(b.u64)));
                st.push_back({ValKind::I32, lt ? 1u : 0u, 0, {}});
                ++pc;
                break;
            }
            case 0xfe15: { // initobj !0
                const auto addr = pop();
                if (addr.kind == ValKind::OutParamAddr) {
                    outcome.out_value = Slot{};
                    outcome.out_written = true;
                } else if (addr.kind == ValKind::LocalAddr && addr.u64 == 0u) {
                    locals.at(addr.u32) = slot_to_val(Slot{});
                } else {
                    fail(frame, ins.il, 3, "invalid initobj target");
                    return false;
                }
                ++pc;
                break;
            }
            case 0xfe1c: // sizeof !!0
                st.push_back({ValKind::I32, element_size(), 0, {}});
                ++pc;
                break;
            case 0x28: case 0x6f: case 0x73: { // call, callvirt, newobj
                if (edge.service != Service::None) {
                    bool threw = false;
                    if (!exec_service(frame, ins, edge, st, threw)) return false;
                    ++pc;
                    break;
                }
                const auto callee_id = edge.callee;
                const auto& callee = self.bodies_[callee_id];
                std::vector<Val> cargs(callee.arg_count);
                for (size_t k = callee.arg_count; k-- > 0;) cargs[k] = pop();
                // Special case: constrained Int32.CompareTo receives arg0 as address in caller's frame.
                if (callee_id == BInt32CompareTo && !cargs.empty() && cargs[0].kind == ValKind::LocalAddr &&
                    cargs[0].u64 == 1u) {
                    cargs[0] = args.at(cargs[0].u32);
                }
                if (trace) {
                    trace->record(frame.image, frame.fn.method, ins.il, ins.operand,
                                  callee.image, callee.fn.method, "enter");
                }
                Val child_ret{};
                const bool ok = exec_body(callee_id, cargs, child_ret);
                if (trace) {
                    trace->record(frame.image, frame.fn.method, ins.il, ins.operand,
                                  callee.image, callee.fn.method, ok ? "return" : "unwind");
                }
                if (!ok) return false;
                if (callee.has_return) st.push_back(child_ret);
                ++pc;
                break;
            }
            default:
                fail(frame, ins.il, 3, "unhandled Stack opcode");
                return false;
            }
        }
        fail(frame, 0, 3, "Stack method fell through");
        return false;
    }
};

LinkedStack::Outcome LinkedStack::run(ListAddStorage* int_receiver, SlotStorage* slot_receiver,
                                      Slot arg0, Slot arg1, uint32_t external_array,
                                      const Host& host, const interp::Options& options, Trace* trace) const {
    Runner runner{*this, int_receiver, slot_receiver, external_array, host, options, trace};
    const bool has_recv = int_receiver != nullptr || slot_receiver != nullptr;
    std::vector<Runner::Val> args;
    args.push_back({Runner::ValKind::StackRef, 0, has_recv ? 1u : 0u, {}});

    switch (entry_) {
    case Entry::Ctor0: case Entry::GetCount: case Entry::GetCapacity:
    case Entry::Clear: case Entry::TrimExcess0: case Entry::Peek:
    case Entry::Pop: case Entry::ToArray:
        break;
    case Entry::CtorCap: case Entry::TrimExcessCap: case Entry::EnsureCapacity:
        args.push_back({Runner::ValKind::I32, arg0.bits & 0xffffffffu, 0, arg0});
        break;
    case Entry::Push: case Entry::Contains:
        args.push_back(runner.slot_to_val(arg0));
        break;
    case Entry::TryPeek: case Entry::TryPop:
        args.push_back({Runner::ValKind::OutParamAddr, 0, 0, {}});
        break;
    case Entry::CopyTo:
        args.push_back({Runner::ValKind::ArrayRef, 0, external_array ? 2u : 0u, {}});
        args.push_back({Runner::ValKind::I32, arg1.bits & 0xffffffffu, 0, arg1});
        break;
    }

    Runner::Val ret{};
    const bool ok = runner.exec_body(root_, args, ret);
    runner.outcome.status.steps = runner.steps;
    if (ok && bodies_[root_].has_return) {
        if (entry_ == Entry::ToArray) {
            runner.outcome.returned_array = (ret.u32 >= 3) ? runner.arrays_.at(ret.u32 - 3).external_id : 0u;
        } else {
            runner.outcome.has_result = true;
            if (entry_ == Entry::GetCount || entry_ == Entry::GetCapacity ||
                entry_ == Entry::Contains || entry_ == Entry::TryPeek ||
                entry_ == Entry::TryPop || entry_ == Entry::EnsureCapacity) {
                runner.outcome.result = {ret.u64 & 0xffffffffu, static_cast<uint32_t>(Kind::I32), 0, 0, 0};
            } else {
                runner.outcome.result = runner.val_to_slot(ret);
            }
        }
    }
    return runner.outcome;
}

LinkedStack::Outcome LinkedStack::execute_int(ListAddStorage* receiver, Slot arg0, Slot arg1,
                                              uint32_t external_array, const Host& host,
                                              const interp::Options& options, Trace* trace) const {
    return run(receiver, nullptr, arg0, arg1, external_array, host, options, trace);
}

LinkedStack::Outcome LinkedStack::execute_slot(SlotStorage* receiver, Slot arg0, Slot arg1,
                                               uint32_t external_array, const Host& host,
                                               const interp::Options& options, Trace* trace) const {
    return run(nullptr, receiver, arg0, arg1, external_array, host, options, trace);
}

}  // namespace novaclr::vm::typed
