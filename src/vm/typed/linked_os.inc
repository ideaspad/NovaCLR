// Included by managed_calls.cpp so the image-owned graph outlives every site.
#include "metadata/user_string.h"
#include "vm/typed/linked_os.h"
#include "vm/typed/linked_signature.h"
#include "vm/typed/strings.h"

#include <algorithm>
#include <array>
#include <deque>
#include <initializer_list>
#include <limits>
#include <string_view>

namespace novaclr::vm::typed {
namespace os_il {

inline void require(bool condition, const char* reason) {
    if (!condition) throw metadata::ParseError{5, 0, reason};
}

inline void check_image(const Module& core) {
    constexpr std::string_view hash_x64 = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28";
    constexpr std::string_view hash_x86 = "d905ac7b156baf8de3e698f8d55ab615efe10f31945b8cb109e52c02dbc5aa9f";
    constexpr auto hex = "0123456789abcdef";
    require(linked_core_module(core), "invalid OperatingSystem implementation");
    std::string_view hash = hash_x64;
    if constexpr (sizeof(void*) == 4) hash = hash_x86;
    size_t i = 0;
    for (const auto b : core.image.sha256) {
        require(hash[i++] == hex[b >> 4] && hash[i++] == hex[b & 15], "unverified OperatingSystem image");
    }
}

inline bool is_platform_guard(std::string_view name) noexcept {
    return name == "IsWindows" || name == "IsLinux" || name == "IsMacOS" ||
           name == "IsFreeBSD" || name == "IsAndroid" || name == "IsIOS" ||
           name == "IsTvOS" || name == "IsWatchOS" || name == "IsBrowser" ||
           name == "IsWasi" || name == "IsMacCatalyst";
}

inline bool blob_equals(const Module& core, metadata::FileRange blob, std::initializer_list<uint8_t> expected) {
    if (blob.size != expected.size() || blob.offset > core.image.bytes.size() ||
        blob.size > core.image.bytes.size() - blob.offset) return false;
    return std::equal(expected.begin(), expected.end(), core.image.bytes.data() + blob.offset);
}

inline bool read_compressed(const std::vector<uint8_t>& bytes, size_t& pos, size_t end, uint32_t& out) {
    if (pos >= end) return false;
    const uint8_t b0 = bytes[pos++];
    if ((b0 & 0x80u) == 0) {
        out = b0;
        return true;
    }
    if ((b0 & 0xc0u) == 0x80u) {
        if (pos >= end) return false;
        out = (static_cast<uint32_t>(b0 & 0x3fu) << 8) | bytes[pos++];
        return true;
    }
    if ((b0 & 0xe0u) == 0xc0u) {
        if (end - pos < 3) return false;
        out = (static_cast<uint32_t>(b0 & 0x1fu) << 24) | (static_cast<uint32_t>(bytes[pos]) << 16) |
              (static_cast<uint32_t>(bytes[pos + 1]) << 8) | bytes[pos + 2];
        pos += 3;
        return true;
    }
    return false;
}

inline bool match_valuetype_typedef(const Module& core, metadata::FileRange blob, size_t pos,
                                    std::string_view ns, std::string_view name) {
    const size_t end = blob.offset + blob.size;
    if (pos >= end || core.image.bytes.at(pos++) != 0x11u) return false;
    uint32_t coded = 0;
    if (!read_compressed(core.image.bytes, pos, end, coded) || pos != end) return false;
    if ((coded & 3u) != 0) return false;
    const uint32_t rid = coded >> 2;
    if (!rid || rid > core.tables.count(2)) return false;
    return core.tables.string(core.tables.get(2, rid, 1)) == name &&
           core.tables.string(core.tables.get(2, rid, 2)) == ns;
}

inline bool match_string_comparison_equals(const Module& core, metadata::FileRange blob) {
    if (blob.size < 6 || blob.offset > core.image.bytes.size() ||
        blob.size > core.image.bytes.size() - blob.offset) return false;
    const auto* p = core.image.bytes.data() + blob.offset;
    return p[0] == 0x20u && p[1] == 2u && p[2] == 2u && p[3] == 0x0eu &&
           match_valuetype_typedef(core, blob, blob.offset + 4, "System", "StringComparison");
}

inline bool match_string_comparison_check(const Module& core, metadata::FileRange blob) {
    if (blob.size < 5 || blob.offset > core.image.bytes.size() ||
        blob.size > core.image.bytes.size() - blob.offset) return false;
    const auto* p = core.image.bytes.data() + blob.offset;
    return p[0] == 0x00u && p[1] == 1u && p[2] == 1u &&
           match_valuetype_typedef(core, blob, blob.offset + 3, "System", "StringComparison");
}

inline void check_operating_system_type(const Module& core, uint32_t owner) {
    const auto& t = core.tables;
    const auto row = owner & 0xffffffu;
    require((owner >> 24) == 2 && row && row <= t.count(2), "invalid OperatingSystem TypeDef");
    const auto& cls = core.classes.at(owner);
    require(cls.sealed && !cls.value_type && !cls.generic && !cls.initializer && !cls.is_interface &&
            t.string(t.get(2, row, 1)) == "OperatingSystem" &&
            t.string(t.get(2, row, 2)) == "System" &&
            (t.get(2, row, 0) & 0x1fu) == 1 && (cls.base >> 24) == 2 &&
            t.get(2, row, 3) == ((cls.base & 0xffffffu) << 2),
            "invalid OperatingSystem type layout");
    const auto base = cls.base & 0xffffffu;
    require(t.string(t.get(2, base, 1)) == "Object" &&
            t.string(t.get(2, base, 2)) == "System" &&
            !t.get(2, base, 3) && !core.classes.at(cls.base).initializer,
            "invalid OperatingSystem base type");
}

inline const Method& checked_method(const Module& core, uint32_t token) {
    const auto rid = token & 0xffffffu;
    require((token >> 24) == 6 && rid && rid <= core.image.methods.size(), "expected CoreLib MethodDef");
    const auto& method = core.image.methods.at(rid - 1);
    const auto& t = core.tables;
    const auto sig = t.blob(t.get(6, rid, 4));
    require(method.token == token && method.name == t.string(t.get(6, rid, 3)) &&
            method.flags == t.get(6, rid, 2) && method.impl_flags == t.get(6, rid, 1) &&
            method.rva == t.get(6, rid, 0) &&
            sig.offset == method.signature_offset && sig.size == method.signature_size,
            "mismatched CoreLib MethodDef metadata");
    return method;
}

inline void decode_checked_body(const Module& core, const Method& method, Function& fn,
                                std::initializer_list<uint8_t> expected_locals) {
    const auto& t = core.tables;
    const auto rid = method.token & 0xffffffu;
    require(method.rva != 0 && !method.has_sections && method.il_size > 0 && method.il_size <= 1024,
            "invalid OperatingSystem IL body");
    const auto header = core.pe.method_body(method.rva, t.offset(6, rid, 0),
                                            {t.count(1), t.count(2), t.count(27)});
    require(!header.has_sections && header.il.offset == method.il_offset &&
            header.il.size == method.il_size && header.max_stack == method.max_stack &&
            method.max_stack <= 16, "invalid OperatingSystem method header");
    if (expected_locals.size() == 0) {
        require(!method.local_count && !method.local_signature && !header.local_signature,
                "unexpected OperatingSystem locals");
    } else {
        require(method.local_signature == header.local_signature &&
                (method.local_signature >> 24) == 0x11u, "missing OperatingSystem locals signature");
        const uint32_t sas_rid = method.local_signature & 0xffffffu;
        require(sas_rid && sas_rid <= t.count(0x11), "invalid StandAloneSig row");
        const auto blob = t.blob(t.get(0x11, sas_rid, 0));
        require(blob_equals(core, blob, expected_locals), "unexpected OperatingSystem locals signature");
    }
    fn.method = &method;
    fn.owner = core.owners.at(method.token);
    fn.origin = &core.image;
    decode(core, fn);
    for (const auto& ins : fn.code) {
        require(!ins.constraint && !ins.tail && !ins.read_only && !ins.alignment && !ins.is_volatile,
                "unsupported OperatingSystem instruction prefix");
    }
}

struct AbstractValue {
    uint8_t tag = 0;  // LinkedOs::Tag
    bool has_const = false;
    uint32_t const_u32 = 0;
};

}  // namespace os_il

LinkedOs::LinkedOs(const Module& core, uint32_t method_token, uint32_t owner_token) {
    using namespace os_il;
    check_image(core);
    check_operating_system_type(core, owner_token);

    const auto& t = core.tables;
    const auto& entry_method = checked_method(core, method_token);
    require(core.owners.at(method_token) == owner_token &&
            entry_method.type == "System.OperatingSystem" &&
            entry_method.flags == 0x0096u && entry_method.calling_convention == 0,
            "invalid OperatingSystem entry declaration");

    const auto entry_sig = t.blob(t.get(6, method_token & 0xffffffu, 4));
    if (is_platform_guard(entry_method.name)) {
        takes_platform_ = false;
        require(entry_method.impl_flags == 0 && entry_method.parameter_count == 0 &&
                blob_equals(core, entry_sig, {0x00, 0x00, 0x02}),
                "invalid OperatingSystem guard signature");
    } else if (entry_method.name == "IsOSPlatform") {
        takes_platform_ = true;
        require(entry_method.impl_flags == 0x0100u && entry_method.parameter_count == 1 &&
                blob_equals(core, entry_sig, {0x00, 0x01, 0x02, 0x0e}),
                "invalid IsOSPlatform signature");
    } else {
        require(false, "unsupported OperatingSystem method");
    }

    auto add_body = [&](const Method& method, std::vector<Tag> params, std::vector<Tag> locals,
                        Tag result, std::initializer_list<uint8_t> expected_locals,
                        bool has_const = false, size_t const_index = 0, uint32_t const_val = 0) -> uint32_t {
        const auto it = edges_.find(method.token);
        if (it != edges_.end()) {
            require(it->second.body != UINT32_MAX, "conflicting OperatingSystem edge");
            return it->second.body;
        }
        Body body;
        decode_checked_body(core, method, body.fn, expected_locals);
        body.params = std::move(params);
        body.locals = std::move(locals);
        body.result = result;
        body.const_i32_arg = has_const;
        body.const_i32_index = const_index;
        body.const_i32_value = const_val;
        const uint32_t idx = static_cast<uint32_t>(bodies_.size());
        bytes_ += method.il_size;
        bodies_.push_back(std::move(body));
        edges_.emplace(method.token, Edge{idx, Service::None, nullptr});
        return idx;
    };

    const uint32_t entry_idx = add_body(
        entry_method,
        takes_platform_ ? std::vector<Tag>{Tag::String} : std::vector<Tag>{},
        {},
        Tag::I32,
        {});
    bodies_[entry_idx].fn.signature.instance = false;
    bodies_[entry_idx].fn.signature.result = {Kind::I32};
    if (takes_platform_) bodies_[entry_idx].fn.signature.parameters.push_back({Kind::String});

    const metadata::UserStringHeap us_heap(core.pe);

    // Resolve CoreLib callees, fields, and #US literals reachable from the entry.
    for (size_t bi = 0; bi < bodies_.size(); ++bi) {
        const auto code_size = bodies_[bi].fn.code.size();
        const auto body_il_offset = bodies_[bi].fn.method->il_offset;
        for (size_t ii = 0; ii < code_size; ++ii) {
            const Instruction ins = bodies_[bi].fn.code[ii];
            if (ins.op == 0x72u) {
                if (!us_.count(ins.operand)) {
                    auto literal = us_heap.read_with_control_flags(ins.operand, body_il_offset + ins.il, 256);
                    us_.emplace(ins.operand, std::move(literal));
                }
                continue;
            }
            if (ins.op == 0x7bu || ins.op == 0x7cu || ins.op == 0x7eu) {
                const uint32_t tok = ins.operand;
                const uint32_t rid = tok & 0xffffffu;
                require((tok >> 24) == 4 && rid && rid <= t.count(4), "expected CoreLib FieldDef");
                const uint32_t fflags = t.get(4, rid, 0);
                const auto fname = t.string(t.get(4, rid, 1));
                const auto fsig = t.blob(t.get(4, rid, 2));
                const uint32_t fowner = core.owners.at(tok);
                const uint32_t orow = fowner & 0xffffffu;
                const auto oname = t.string(t.get(2, orow, 1));
                const auto ons = t.string(t.get(2, orow, 2));
                if (ins.op == 0x7bu && ons == "System" && oname == "String" &&
                    fname == "_stringLength" && fflags == 0x00a1u && blob_equals(core, fsig, {0x06, 0x08})) {
                    require(!string_length_field_ || string_length_field_ == tok, "conflicting _stringLength");
                    string_length_field_ = tok;
                } else if (ins.op == 0x7cu && ons == "System" && oname == "String" &&
                           fname == "_firstChar" && fflags == 0x0081u && blob_equals(core, fsig, {0x06, 0x03})) {
                    require(!string_first_char_field_ || string_first_char_field_ == tok, "conflicting _firstChar");
                    string_first_char_field_ = tok;
                } else if (ins.op == 0x7eu && ons == "System" && oname == "IntPtr" &&
                           fname == "Zero" && fflags == 0x0036u && blob_equals(core, fsig, {0x06, 0x18}) &&
                           !core.classes.at(fowner).initializer) {
                    require(!intptr_zero_field_ || intptr_zero_field_ == tok, "conflicting IntPtr.Zero");
                    intptr_zero_field_ = tok;
                } else {
                    // Ignore fields on unreachable arms of String::Equals (e.g. CompareInfo::Invariant);
                    // verify_body enforces that every reachable field instruction uses a verified field token.
                }
                continue;
            }
            if (ins.op != 0x28u && ins.op != 0x6fu && ins.op != 0x73u) continue;
            if (!takes_platform_) require(false, "unexpected call in OperatingSystem guard");
            const uint32_t tok = ins.operand;
            if (edges_.count(tok)) continue;

            if ((tok >> 24) == 0x2bu) {
                const uint32_t rid = tok & 0xffffffu;
                require(rid && rid <= t.count(0x2b), "invalid MethodSpec row");
                const uint32_t coded = t.get(0x2b, rid, 0);
                const auto inst = t.blob(t.get(0x2b, rid, 1));
                if ((coded & 1u) != 0) continue;
                const uint32_t base_tok = 0x06000000u | (coded >> 1);
                const auto& base = checked_method(core, base_tok);
                const auto bsig = t.blob(t.get(6, base_tok & 0xffffffu, 4));
                if (base.type == "System.Runtime.CompilerServices.Unsafe" &&
                    base.flags == 0x0096u && base.impl_flags == 0x0100u) {
                    if (base.name == "AddByteOffset" &&
                        blob_equals(core, bsig, {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x18}) &&
                        blob_equals(core, inst, {0x0a, 1, 0x03})) {
                        edges_.emplace(tok, Edge{UINT32_MAX, Service::UnsafeAddByteOffset, &base});
                    } else if (base.name == "As" &&
                               blob_equals(core, bsig, {0x10, 2, 1, 0x10, 0x1e, 1, 0x10, 0x1e, 0}) &&
                               blob_equals(core, inst, {0x0a, 2, 0x03, 0x05})) {
                        edges_.emplace(tok, Edge{UINT32_MAX, Service::UnsafeAsCharToByte, &base});
                    } else if (base.name == "ReadUnaligned" &&
                               blob_equals(core, bsig, {0x10, 1, 1, 0x1e, 0, 0x10, 0x05}) &&
                               blob_equals(core, inst, {0x0a, 1, 0x0b})) {
                        edges_.emplace(tok, Edge{UINT32_MAX, Service::UnsafeReadUnalignedU64, &base});
                    } else if (base.name == "ReadUnaligned" &&
                               blob_equals(core, bsig, {0x10, 1, 1, 0x1e, 0, 0x10, 0x05}) &&
                               blob_equals(core, inst, {0x0a, 1, 0x09})) {
                        edges_.emplace(tok, Edge{UINT32_MAX, Service::UnsafeReadUnalignedU32, &base});
                    }
                }
                continue;
            }
            if ((tok >> 24) != 6) continue;
            const auto& callee = checked_method(core, tok);
            const auto csig = t.blob(t.get(6, tok & 0xffffffu, 4));
            if (callee.type == "System.ArgumentNullException" && callee.name == "ThrowIfNull" &&
                callee.flags == 0x0096u && callee.impl_flags == 0 &&
                blob_equals(core, csig, {0x00, 2, 1, 0x1c, 0x0e})) {
                add_body(callee, {Tag::String, Tag::String}, {}, Tag::Void, {});
            } else if (callee.type == "System.ArgumentNullException" && callee.name == "Throw" &&
                       callee.flags == 0x0093u && callee.impl_flags == 0 &&
                       blob_equals(core, csig, {0x00, 1, 1, 0x0e})) {
                add_body(callee, {Tag::String}, {}, Tag::Void, {});
            } else if (callee.type == "System.ArgumentNullException" && callee.name == ".ctor" &&
                       callee.flags == 0x1886u && callee.impl_flags == 0 &&
                       blob_equals(core, csig, {0x20, 1, 1, 0x0e})) {
                edges_.emplace(tok, Edge{UINT32_MAX, Service::ArgNullCtor, &callee});
            } else if (callee.type == "System.String" && callee.name == "Equals" &&
                       callee.flags == 0x0086u && callee.impl_flags == 0 &&
                       match_string_comparison_equals(core, csig)) {
                add_body(callee, {Tag::String, Tag::String, Tag::I32}, {}, Tag::I32, {}, true, 2, 5);
            } else if (callee.type == "System.String" && callee.name == "CheckStringComparison" &&
                       callee.flags == 0x0093u && callee.impl_flags == 0 &&
                       match_string_comparison_check(core, csig)) {
                add_body(callee, {Tag::I32}, {}, Tag::Void, {}, true, 0, 5);
            } else if (callee.type == "System.String" && callee.name == "get_Length" &&
                       callee.flags == 0x0886u && callee.impl_flags == 0 &&
                       blob_equals(core, csig, {0x20, 0, 8})) {
                add_body(callee, {Tag::String}, {}, Tag::I32, {});
            } else if (callee.type == "System.String" && callee.name == "EqualsOrdinalIgnoreCaseNoLengthCheck" &&
                       callee.flags == 0x0091u && callee.impl_flags == 0 &&
                       blob_equals(core, csig, {0x00, 2, 2, 0x0e, 0x0e})) {
                add_body(callee, {Tag::String, Tag::String}, {}, Tag::I32, {});
            } else if (callee.type == "System.String" && callee.name == "GetRawStringData" &&
                       callee.flags == 0x0083u && callee.impl_flags == 0 &&
                       blob_equals(core, csig, {0x20, 0, 0x10, 0x03})) {
                add_body(callee, {Tag::String}, {}, Tag::CharRef, {});
            } else if (callee.type == "System.Globalization.Ordinal" && callee.name == "EqualsIgnoreCase" &&
                       callee.flags == 0x0093u && callee.impl_flags == 0x0100u &&
                       !core.classes.at(core.owners.at(tok)).initializer &&
                       blob_equals(core, csig, {0x00, 3, 2, 0x10, 0x03, 0x10, 0x03, 8})) {
                add_body(callee, {Tag::CharRef, Tag::CharRef, Tag::I32}, {}, Tag::I32, {});
            } else if (callee.type == "System.Globalization.Ordinal" && callee.name == "EqualsIgnoreCase_Scalar" &&
                       callee.flags == 0x0093u && callee.impl_flags == 0 &&
                       !core.classes.at(core.owners.at(tok)).initializer &&
                       blob_equals(core, csig, {0x00, 3, 2, 0x10, 0x03, 0x10, 0x03, 8})) {
                add_body(callee, {Tag::CharRef, Tag::CharRef, Tag::I32},
                         {Tag::IntPtr, Tag::I64, Tag::I64, Tag::I32, Tag::I32, Tag::I64},
                         Tag::I32, {0x07, 6, 0x18, 0x0b, 0x0b, 0x09, 0x09, 0x0b});
            } else if (callee.type == "System.Runtime.Intrinsics.Vector128" &&
                       callee.name == "get_IsHardwareAccelerated" &&
                       callee.flags == 0x0896u && callee.impl_flags == 0 &&
                       blob_equals(core, csig, {0x00, 0, 2})) {
                edges_.emplace(tok, Edge{UINT32_MAX, Service::Vector128Accelerated, &callee});
            } else if (callee.type == "System.Text.Unicode.Utf16Utility" &&
                       callee.name == "AllCharsInUInt32AreAscii" &&
                       callee.flags == 0x0093u && callee.impl_flags == 0x0100u &&
                       !core.classes.at(core.owners.at(tok)).initializer &&
                       blob_equals(core, csig, {0x00, 1, 2, 9})) {
                add_body(callee, {Tag::I32}, {}, Tag::I32, {});
            } else if (callee.type == "System.Text.Unicode.Utf16Utility" &&
                       callee.name == "AllCharsInUInt64AreAscii" &&
                       callee.flags == 0x0093u && callee.impl_flags == 0x0100u &&
                       !core.classes.at(core.owners.at(tok)).initializer &&
                       blob_equals(core, csig, {0x00, 1, 2, 0x0b})) {
                add_body(callee, {Tag::I64}, {}, Tag::I32, {});
            } else if (callee.type == "System.Text.Unicode.Utf16Utility" &&
                       callee.name == "UInt32OrdinalIgnoreCaseAscii" &&
                       callee.flags == 0x0093u && callee.impl_flags == 0x0100u &&
                       !core.classes.at(core.owners.at(tok)).initializer &&
                       blob_equals(core, csig, {0x00, 2, 2, 9, 9})) {
                add_body(callee, {Tag::I32, Tag::I32}, {Tag::I32}, Tag::I32, {0x07, 1, 9});
            } else if (callee.type == "System.Text.Unicode.Utf16Utility" &&
                       callee.name == "UInt64OrdinalIgnoreCaseAscii" &&
                       callee.flags == 0x0093u && callee.impl_flags == 0x0100u &&
                       !core.classes.at(core.owners.at(tok)).initializer &&
                       blob_equals(core, csig, {0x00, 2, 2, 0x0b, 0x0b})) {
                add_body(callee, {Tag::I64, Tag::I64}, {Tag::I64}, Tag::I32, {0x07, 1, 0x0b});
            } else if (callee.type == "System.Globalization.Ordinal" &&
                       callee.name == "CompareStringIgnoreCase" &&
                       callee.flags == 0x0093u && callee.impl_flags == 0 &&
                       blob_equals(core, csig, {0x00, 4, 8, 0x10, 0x03, 8, 0x10, 0x03, 8})) {
                edges_.emplace(tok, Edge{UINT32_MAX, Service::NonAsciiFallback, &callee});
            }
        }
    }

    for (size_t i = 0; i < bodies_.size(); ++i) verify_body(i);
}

void LinkedOs::verify_body(size_t body_index) const {
    using namespace os_il;
    const auto& body = bodies_.at(body_index);
    const auto& code = body.fn.code;
    require(!code.empty(), "empty OperatingSystem IL body");
    const size_t max_stack = body.fn.method->max_stack;

    using State = std::vector<AbstractValue>;
    std::vector<bool> visited(code.size(), false);
    std::vector<State> states(code.size());
    std::deque<size_t> work;

    const auto enqueue = [&](size_t target, const State& next) {
        require(target < code.size(), "OperatingSystem CFG branch out of bounds");
        if (!visited[target]) {
            visited[target] = true;
            states[target] = next;
            work.push_back(target);
            return;
        }
        auto& prev = states[target];
        require(prev.size() == next.size(), "OperatingSystem stack height mismatch at join");
        bool changed = false;
        for (size_t i = 0; i < prev.size(); ++i) {
            require(prev[i].tag == next[i].tag, "OperatingSystem stack type mismatch at join");
            if (prev[i].has_const && (!next[i].has_const || prev[i].const_u32 != next[i].const_u32)) {
                prev[i].has_const = false;
                prev[i].const_u32 = 0;
                changed = true;
            }
        }
        if (changed) work.push_back(target);
    };

    enqueue(0, {});

    while (!work.empty()) {
        const size_t pc = work.front();
        work.pop_front();
        const auto& ins = code[pc];
        State st = states[pc];

        const auto push = [&](Tag tag, bool has_c = false, uint32_t cv = 0) {
            require(st.size() < max_stack, "OperatingSystem stack overflow");
            st.push_back({static_cast<uint8_t>(tag), has_c, cv});
        };
        const auto pop = [&]() -> AbstractValue {
            require(!st.empty(), "OperatingSystem stack underflow");
            const auto v = st.back();
            st.pop_back();
            return v;
        };
        const auto pop_tag = [&](Tag expected) -> AbstractValue {
            const auto v = pop();
            require(static_cast<Tag>(v.tag) == expected, "OperatingSystem operand type mismatch");
            return v;
        };

        switch (ins.op) {
        case 0x00u:
            enqueue(pc + 1, st);
            break;
        case 0x02u: case 0x03u: case 0x04u: case 0x05u: case 0x0eu: {
            require(ins.operand < body.params.size(), "OperatingSystem arg out of range");
            const bool known = body.const_i32_arg && ins.operand == body.const_i32_index;
            push(body.params[ins.operand], known, known ? body.const_i32_value : 0);
            enqueue(pc + 1, st);
            break;
        }
        case 0x10u: {
            require(ins.operand < body.params.size(), "OperatingSystem starg out of range");
            require(!(body.const_i32_arg && ins.operand == body.const_i32_index),
                    "cannot mutate constant argument");
            pop_tag(body.params[ins.operand]);
            enqueue(pc + 1, st);
            break;
        }
        case 0x06u: case 0x07u: case 0x08u: case 0x09u: case 0x11u: {
            require(ins.operand < body.locals.size(), "OperatingSystem local out of range");
            push(body.locals[ins.operand]);
            enqueue(pc + 1, st);
            break;
        }
        case 0x0au: case 0x0bu: case 0x0cu: case 0x0du: case 0x13u: {
            require(ins.operand < body.locals.size(), "OperatingSystem stloc out of range");
            pop_tag(body.locals[ins.operand]);
            enqueue(pc + 1, st);
            break;
        }
        case 0x14u:
            push(Tag::String);
            enqueue(pc + 1, st);
            break;
        case 0x15u: case 0x16u: case 0x17u: case 0x18u: case 0x19u: case 0x1au:
        case 0x1bu: case 0x1cu: case 0x1du: case 0x1eu: case 0x1fu: case 0x20u:
            push(Tag::I32, true, ins.operand);
            enqueue(pc + 1, st);
            break;
        case 0x21u:
            push(Tag::I64);
            enqueue(pc + 1, st);
            break;
        case 0x72u:
            require(us_.count(ins.operand) != 0, "unverified OperatingSystem user string");
            push(Tag::String);
            enqueue(pc + 1, st);
            break;
        case 0x7bu:
            require(string_length_field_ && ins.operand == string_length_field_, "unverified ldfld");
            pop_tag(Tag::String);
            push(Tag::I32);
            enqueue(pc + 1, st);
            break;
        case 0x7cu:
            require(string_first_char_field_ && ins.operand == string_first_char_field_, "unverified ldflda");
            pop_tag(Tag::String);
            push(Tag::CharRef);
            enqueue(pc + 1, st);
            break;
        case 0x7eu:
            require(intptr_zero_field_ && ins.operand == intptr_zero_field_, "unverified ldsfld");
            push(Tag::IntPtr);
            enqueue(pc + 1, st);
            break;
        case 0x49u:
            pop_tag(Tag::CharRef);
            push(Tag::I32);
            enqueue(pc + 1, st);
            break;
        case 0x58u: {
            const auto r = pop();
            const auto l = pop();
            const auto lt = static_cast<Tag>(l.tag);
            require(l.tag == r.tag && (lt == Tag::I32 || lt == Tag::I64 || lt == Tag::IntPtr),
                    "invalid OperatingSystem add");
            push(lt);
            enqueue(pc + 1, st);
            break;
        }
        case 0x59u: {
            pop_tag(Tag::I32);
            pop_tag(Tag::I32);
            push(Tag::I32);
            enqueue(pc + 1, st);
            break;
        }
        case 0x5fu: case 0x60u: case 0x61u: {
            const auto r = pop();
            const auto l = pop();
            const auto lt = static_cast<Tag>(l.tag);
            require(l.tag == r.tag && (lt == Tag::I32 || lt == Tag::I64), "invalid OperatingSystem bitwise");
            push(lt);
            enqueue(pc + 1, st);
            break;
        }
        case 0x62u: case 0x64u: {
            pop_tag(Tag::I32);
            const auto l = pop();
            const auto lt = static_cast<Tag>(l.tag);
            require(lt == Tag::I32 || lt == Tag::I64, "invalid OperatingSystem shift");
            push(lt);
            enqueue(pc + 1, st);
            break;
        }
        case 0x6au:
            pop_tag(Tag::I32);
            push(Tag::I64);
            enqueue(pc + 1, st);
            break;
        case 0x6du: {
            const auto v = pop();
            const auto vt = static_cast<Tag>(v.tag);
            require(vt == Tag::I32 || vt == Tag::I64, "invalid OperatingSystem conv.u4");
            push(Tag::I32);
            enqueue(pc + 1, st);
            break;
        }
        case 0xd3u:
            pop_tag(Tag::I32);
            push(Tag::IntPtr);
            enqueue(pc + 1, st);
            break;
        case 0xfe01u: {
            const auto r = pop();
            const auto l = pop();
            const auto lt = static_cast<Tag>(l.tag);
            require(l.tag == r.tag && (lt == Tag::I32 || lt == Tag::I64), "invalid OperatingSystem ceq");
            push(Tag::I32);
            enqueue(pc + 1, st);
            break;
        }
        case 0x2bu: case 0x38u:
            enqueue(ins.target, st);
            break;
        case 0x2cu: case 0x39u: case 0x2du: case 0x3au: {
            const auto v = pop();
            const auto vt = static_cast<Tag>(v.tag);
            require(vt == Tag::I32 || vt == Tag::String, "invalid OperatingSystem brfalse/brtrue");
            const bool br_true = ins.op == 0x2du || ins.op == 0x3au;
            if (vt == Tag::I32 && v.has_const) {
                const bool taken = br_true ? (v.const_u32 != 0) : (v.const_u32 == 0);
                enqueue(taken ? ins.target : pc + 1, st);
            } else {
                enqueue(ins.target, st);
                enqueue(pc + 1, st);
            }
            break;
        }
        case 0x2eu: case 0x3bu: case 0x33u: case 0x40u:
        case 0x34u: case 0x41u: case 0x35u: case 0x42u:
        case 0x36u: case 0x43u: case 0x37u: case 0x44u: {
            const auto r = pop();
            const auto l = pop();
            const auto lt = static_cast<Tag>(l.tag);
            const bool ref_neq = (ins.op == 0x33u || ins.op == 0x40u) && lt == Tag::String && r.tag == l.tag;
            require(ref_neq || (lt == Tag::I32 && r.tag == l.tag), "invalid OperatingSystem comparison branch");
            if (lt == Tag::I32 && l.has_const && r.has_const) {
                bool taken = false;
                if (ins.op == 0x2eu || ins.op == 0x3bu) taken = l.const_u32 == r.const_u32;
                else if (ins.op == 0x33u || ins.op == 0x40u) taken = l.const_u32 != r.const_u32;
                else if (ins.op == 0x34u || ins.op == 0x41u) taken = l.const_u32 >= r.const_u32;
                else if (ins.op == 0x35u || ins.op == 0x42u) taken = l.const_u32 > r.const_u32;
                else if (ins.op == 0x36u || ins.op == 0x43u) taken = l.const_u32 <= r.const_u32;
                else taken = l.const_u32 < r.const_u32;
                enqueue(taken ? ins.target : pc + 1, st);
            } else {
                enqueue(ins.target, st);
                enqueue(pc + 1, st);
            }
            break;
        }
        case 0x45u: {
            const auto idx = pop_tag(Tag::I32);
            require(idx.has_const && idx.const_u32 < ins.targets.size(),
                    "OperatingSystem switch requires constant verified arm");
            enqueue(ins.targets[idx.const_u32], st);
            break;
        }
        case 0x28u: case 0x6fu: case 0x73u: {
            const auto it = edges_.find(ins.operand);
            require(it != edges_.end(), "unverified OperatingSystem call edge");
            const auto& edge = it->second;
            if (edge.body != UINT32_MAX) {
                require(ins.op != 0x73u, "unexpected newobj on non-constructor");
                const auto& callee = bodies_.at(edge.body);
                require(st.size() >= callee.params.size(), "OperatingSystem call underflow");
                for (size_t k = callee.params.size(); k > 0; --k) {
                    const auto arg = pop_tag(callee.params[k - 1]);
                    if (callee.const_i32_arg && (k - 1) == callee.const_i32_index) {
                        require(arg.has_const && arg.const_u32 == callee.const_i32_value,
                                "OperatingSystem constant parameter mismatch");
                    }
                }
                if (callee.result != Tag::Void) push(callee.result);
                enqueue(pc + 1, st);
            } else {
                switch (edge.service) {
                case Service::ArgNullCtor:
                    require(ins.op == 0x73u, "ArgumentNullException..ctor requires newobj");
                    pop_tag(Tag::String);
                    push(Tag::Exception);
                    break;
                case Service::Vector128Accelerated:
                    require(ins.op == 0x28u, "Vector128.IsHardwareAccelerated requires call");
                    push(Tag::I32, true, 0);
                    break;
                case Service::UnsafeAddByteOffset:
                    require(ins.op == 0x28u, "Unsafe.AddByteOffset requires call");
                    pop_tag(Tag::IntPtr);
                    pop_tag(Tag::CharRef);
                    push(Tag::CharRef);
                    break;
                case Service::UnsafeAsCharToByte:
                    require(ins.op == 0x28u, "Unsafe.As requires call");
                    pop_tag(Tag::CharRef);
                    push(Tag::ByteRef);
                    break;
                case Service::UnsafeReadUnalignedU64:
                    require(ins.op == 0x28u, "Unsafe.ReadUnaligned<ulong> requires call");
                    pop_tag(Tag::ByteRef);
                    push(Tag::I64);
                    break;
                case Service::UnsafeReadUnalignedU32:
                    require(ins.op == 0x28u, "Unsafe.ReadUnaligned<uint> requires call");
                    pop_tag(Tag::ByteRef);
                    push(Tag::I32);
                    break;
                case Service::NonAsciiFallback:
                    require(ins.op == 0x28u, "CompareStringIgnoreCase requires call");
                    pop_tag(Tag::I32);
                    pop_tag(Tag::CharRef);
                    pop_tag(Tag::I32);
                    pop_tag(Tag::CharRef);
                    push(Tag::I32);
                    break;
                default:
                    require(false, "invalid OperatingSystem service");
                }
                enqueue(pc + 1, st);
            }
            break;
        }
        case 0x7au:
            pop_tag(Tag::Exception);
            break;
        case 0x2au:
            if (body.result == Tag::Void) {
                require(st.empty(), "OperatingSystem void return stack non-empty");
            } else {
                pop_tag(body.result);
                require(st.empty(), "OperatingSystem value return stack mismatch");
            }
            break;
        default:
            require(false, "unsupported OperatingSystem IL opcode");
        }
    }
}

struct LinkedOs::Runner {
    struct Value {
        Tag tag = Tag::Void;
        uint64_t bits = 0;   // I32 / I64 / IntPtr / String id (0 = null) / CharRef|ByteRef string id
        uint32_t token = 0;  // CoreLib #US token when core_literal == true
        size_t offset = 0;   // Byte offset for CharRef / ByteRef
        bool core_literal = false;
    };

    const LinkedOs& graph;
    const StringPool& strings;
    uint64_t& budget;
    std::vector<Event>* trace;
    Outcome outcome;

    std::u16string_view view_of(const Value& str) const {
        if (str.core_literal) return graph.us_.at(str.token);
        if (!str.bits) throw ir::Error{6, graph.target().token, 0, "System.NullReferenceException", &graph.image()};
        return strings.text(static_cast<uint32_t>(str.bits));
    }

    uint8_t byte_at(std::u16string_view text, size_t byte_index) const noexcept {
        const uint16_t unit = static_cast<uint16_t>(text[byte_index >> 1]);
        return static_cast<uint8_t>((byte_index & 1u) ? (unit >> 8) : (unit & 0xffu));
    }

    bool same_string(const Value& a, const Value& b) const noexcept {
        if (!a.core_literal && !b.core_literal) return a.bits == b.bits;
        if (a.core_literal && b.core_literal) return a.token == b.token;
        return false;
    }

    bool run(size_t body_index, const std::vector<Value>& initial_args, uint32_t depth, Value& result) {
        const auto& body = graph.bodies_.at(body_index);
        const auto& method = *body.fn.method;
        if (!depth) throw ir::Error{7, method.token, 0, "OperatingSystem call depth", body.fn.origin};

        std::vector<Value> args = initial_args;
        std::vector<Value> locals(body.locals.size());
        for (size_t i = 0; i < body.locals.size(); ++i) locals[i].tag = body.locals[i];
        std::vector<Value> stack;
        stack.reserve(method.max_stack);

        const auto emit = [&](uint32_t il, uint32_t operand, const Method* callee, const char* stage) {
            if (trace) trace->push_back({&method, il, operand, callee, stage});
        };

        size_t pc = 0;
        while (pc < body.fn.code.size()) {
            const auto& ins = body.fn.code[pc];
            if (!budget) throw ir::Error{7, method.token, ins.il, "OperatingSystem instruction budget", body.fn.origin};
            --budget;

            switch (ins.op) {
            case 0x00u:
                ++pc;
                break;
            case 0x02u: case 0x03u: case 0x04u: case 0x05u: case 0x0eu:
                stack.push_back(args.at(ins.operand));
                ++pc;
                break;
            case 0x10u:
                args.at(ins.operand) = stack.back();
                stack.pop_back();
                ++pc;
                break;
            case 0x06u: case 0x07u: case 0x08u: case 0x09u: case 0x11u:
                stack.push_back(locals.at(ins.operand));
                ++pc;
                break;
            case 0x0au: case 0x0bu: case 0x0cu: case 0x0du: case 0x13u:
                locals.at(ins.operand) = stack.back();
                stack.pop_back();
                ++pc;
                break;
            case 0x14u:
                stack.push_back({Tag::String, 0, 0, 0, false});
                ++pc;
                break;
            case 0x15u: case 0x16u: case 0x17u: case 0x18u: case 0x19u: case 0x1au:
            case 0x1bu: case 0x1cu: case 0x1du: case 0x1eu: case 0x1fu: case 0x20u:
                stack.push_back({Tag::I32, ins.operand, 0, 0, false});
                ++pc;
                break;
            case 0x21u:
                stack.push_back({Tag::I64, ins.wide, 0, 0, false});
                ++pc;
                break;
            case 0x72u:
                stack.push_back({Tag::String, 0, ins.operand, 0, true});
                ++pc;
                break;
            case 0x7bu: {
                const auto str = stack.back();
                stack.pop_back();
                const auto text = view_of(str);
                stack.push_back({Tag::I32, static_cast<uint32_t>(text.size()), 0, 0, false});
                ++pc;
                break;
            }
            case 0x7cu: {
                const auto str = stack.back();
                stack.pop_back();
                (void)view_of(str);
                stack.push_back({Tag::CharRef, str.bits, str.token, 0, str.core_literal});
                ++pc;
                break;
            }
            case 0x7eu:
                stack.push_back({Tag::IntPtr, 0, 0, 0, false});
                ++pc;
                break;
            case 0x49u: {
                const auto ref = stack.back();
                stack.pop_back();
                const auto text = view_of(ref);
                const size_t total = text.size() * 2;
                if ((ref.offset & 1u) != 0 || ref.offset > total || total - ref.offset < 2)
                    throw ir::Error{5, method.token, ins.il, "OperatingSystem char read out of bounds", body.fn.origin};
                const uint16_t ch = static_cast<uint16_t>(text[ref.offset >> 1]);
                stack.push_back({Tag::I32, ch, 0, 0, false});
                ++pc;
                break;
            }
            case 0x58u: {
                const auto r = stack.back();
                stack.pop_back();
                auto& l = stack.back();
                if (l.tag == Tag::I32) l.bits = static_cast<uint32_t>(l.bits) + static_cast<uint32_t>(r.bits);
                else l.bits = l.bits + r.bits;
                ++pc;
                break;
            }
            case 0x59u: {
                const auto r = stack.back();
                stack.pop_back();
                auto& l = stack.back();
                l.bits = static_cast<uint32_t>(static_cast<uint32_t>(l.bits) - static_cast<uint32_t>(r.bits));
                ++pc;
                break;
            }
            case 0x5fu: {
                const auto r = stack.back();
                stack.pop_back();
                auto& l = stack.back();
                if (l.tag == Tag::I32) l.bits = static_cast<uint32_t>(l.bits) & static_cast<uint32_t>(r.bits);
                else l.bits &= r.bits;
                ++pc;
                break;
            }
            case 0x60u: {
                const auto r = stack.back();
                stack.pop_back();
                auto& l = stack.back();
                if (l.tag == Tag::I32) l.bits = static_cast<uint32_t>(l.bits) | static_cast<uint32_t>(r.bits);
                else l.bits |= r.bits;
                ++pc;
                break;
            }
            case 0x61u: {
                const auto r = stack.back();
                stack.pop_back();
                auto& l = stack.back();
                if (l.tag == Tag::I32) l.bits = static_cast<uint32_t>(l.bits) ^ static_cast<uint32_t>(r.bits);
                else l.bits ^= r.bits;
                ++pc;
                break;
            }
            case 0x62u: {
                const uint32_t shift = static_cast<uint32_t>(stack.back().bits);
                stack.pop_back();
                auto& l = stack.back();
                if (l.tag == Tag::I32) l.bits = static_cast<uint32_t>(static_cast<uint32_t>(l.bits) << (shift & 31u));
                else l.bits <<= (shift & 63u);
                ++pc;
                break;
            }
            case 0x64u: {
                const uint32_t shift = static_cast<uint32_t>(stack.back().bits);
                stack.pop_back();
                auto& l = stack.back();
                if (l.tag == Tag::I32) l.bits = static_cast<uint32_t>(l.bits) >> (shift & 31u);
                else l.bits >>= (shift & 63u);
                ++pc;
                break;
            }
            case 0x6au: {
                const int32_t v = static_cast<int32_t>(static_cast<uint32_t>(stack.back().bits));
                stack.back() = {Tag::I64, static_cast<uint64_t>(static_cast<int64_t>(v)), 0, 0, false};
                ++pc;
                break;
            }
            case 0x6du: {
                const uint32_t v = static_cast<uint32_t>(stack.back().bits);
                stack.back() = {Tag::I32, v, 0, 0, false};
                ++pc;
                break;
            }
            case 0xd3u: {
                const int32_t v = static_cast<int32_t>(static_cast<uint32_t>(stack.back().bits));
                stack.back() = {Tag::IntPtr, static_cast<uint64_t>(static_cast<int64_t>(v)), 0, 0, false};
                ++pc;
                break;
            }
            case 0xfe01u: {
                const auto r = stack.back();
                stack.pop_back();
                const auto l = stack.back();
                const bool eq = l.tag == Tag::I32
                    ? static_cast<uint32_t>(l.bits) == static_cast<uint32_t>(r.bits)
                    : l.bits == r.bits;
                stack.back() = {Tag::I32, eq ? 1u : 0u, 0, 0, false};
                ++pc;
                break;
            }
            case 0x2bu: case 0x38u:
                pc = ins.target;
                break;
            case 0x2cu: case 0x39u: case 0x2du: case 0x3au: {
                const auto v = stack.back();
                stack.pop_back();
                const bool truthy = v.tag == Tag::String ? (v.core_literal || v.bits != 0)
                                                         : static_cast<uint32_t>(v.bits) != 0;
                const bool taken = (ins.op == 0x2du || ins.op == 0x3au) ? truthy : !truthy;
                pc = taken ? ins.target : pc + 1;
                break;
            }
            case 0x2eu: case 0x3bu: case 0x33u: case 0x40u:
            case 0x34u: case 0x41u: case 0x35u: case 0x42u:
            case 0x36u: case 0x43u: case 0x37u: case 0x44u: {
                const auto r = stack.back();
                stack.pop_back();
                const auto l = stack.back();
                stack.pop_back();
                bool taken = false;
                if (l.tag == Tag::String) {
                    taken = !same_string(l, r);
                } else {
                    const uint32_t a = static_cast<uint32_t>(l.bits);
                    const uint32_t b = static_cast<uint32_t>(r.bits);
                    if (ins.op == 0x2eu || ins.op == 0x3bu) taken = a == b;
                    else if (ins.op == 0x33u || ins.op == 0x40u) taken = a != b;
                    else if (ins.op == 0x34u || ins.op == 0x41u) taken = a >= b;
                    else if (ins.op == 0x35u || ins.op == 0x42u) taken = a > b;
                    else if (ins.op == 0x36u || ins.op == 0x43u) taken = a <= b;
                    else taken = a < b;
                }
                pc = taken ? ins.target : pc + 1;
                break;
            }
            case 0x45u: {
                const uint32_t idx = static_cast<uint32_t>(stack.back().bits);
                stack.pop_back();
                pc = idx < ins.targets.size() ? ins.targets[idx] : pc + 1;
                break;
            }
            case 0x28u: case 0x6fu: case 0x73u: {
                const auto& edge = graph.edges_.at(ins.operand);
                if (edge.body != UINT32_MAX) {
                    const auto& callee = graph.bodies_.at(edge.body);
                    const size_t n = callee.params.size();
                    std::vector<Value> cargs(n);
                    for (size_t k = n; k > 0; --k) {
                        cargs[k - 1] = stack.back();
                        stack.pop_back();
                    }
                    if (ins.op == 0x6fu && !cargs.empty() && cargs[0].tag == Tag::String &&
                        !cargs[0].core_literal && !cargs[0].bits) {
                        throw ir::Error{6, method.token, ins.il, "System.NullReferenceException", body.fn.origin};
                    }
                    emit(ins.il, ins.operand, callee.fn.method, "enter");
                    Value out;
                    const bool ok = run(edge.body, cargs, depth - 1, out);
                    emit(ins.il, ins.operand, callee.fn.method, ok ? "return" : "unwind");
                    if (!ok) return false;
                    if (callee.result != Tag::Void) stack.push_back(out);
                    ++pc;
                    break;
                }
                switch (edge.service) {
                case Service::ArgNullCtor: {
                    const auto param = stack.back();
                    stack.pop_back();
                    emit(ins.il, ins.operand, edge.service_method, "service");
                    stack.push_back({Tag::Exception, param.bits, param.token, 0, param.core_literal});
                    break;
                }
                case Service::Vector128Accelerated:
                    emit(ins.il, ins.operand, edge.service_method, "service");
                    stack.push_back({Tag::I32, 0, 0, 0, false});
                    break;
                case Service::UnsafeAddByteOffset: {
                    const int64_t delta = static_cast<int64_t>(stack.back().bits);
                    stack.pop_back();
                    auto ref = stack.back();
                    stack.pop_back();
                    emit(ins.il, ins.operand, edge.service_method, "service");
                    const auto text = view_of(ref);
                    const size_t total = text.size() * 2;
                    if (delta < 0 || static_cast<uint64_t>(delta) > total ||
                        ref.offset > total - static_cast<size_t>(delta))
                        throw ir::Error{5, method.token, ins.il, "OperatingSystem offset out of bounds", body.fn.origin};
                    ref.offset += static_cast<size_t>(delta);
                    stack.push_back(ref);
                    break;
                }
                case Service::UnsafeAsCharToByte: {
                    auto ref = stack.back();
                    stack.pop_back();
                    emit(ins.il, ins.operand, edge.service_method, "service");
                    ref.tag = Tag::ByteRef;
                    stack.push_back(ref);
                    break;
                }
                case Service::UnsafeReadUnalignedU64: {
                    const auto ref = stack.back();
                    stack.pop_back();
                    emit(ins.il, ins.operand, edge.service_method, "service");
                    const auto text = view_of(ref);
                    const size_t total = text.size() * 2;
                    if (ref.offset > total || total - ref.offset < 8)
                        throw ir::Error{5, method.token, ins.il, "OperatingSystem u64 read out of bounds", body.fn.origin};
                    uint64_t v = 0;
                    for (size_t b = 0; b < 8; ++b) v |= static_cast<uint64_t>(byte_at(text, ref.offset + b)) << (b * 8);
                    stack.push_back({Tag::I64, v, 0, 0, false});
                    break;
                }
                case Service::UnsafeReadUnalignedU32: {
                    const auto ref = stack.back();
                    stack.pop_back();
                    emit(ins.il, ins.operand, edge.service_method, "service");
                    const auto text = view_of(ref);
                    const size_t total = text.size() * 2;
                    if (ref.offset > total || total - ref.offset < 4)
                        throw ir::Error{5, method.token, ins.il, "OperatingSystem u32 read out of bounds", body.fn.origin};
                    uint32_t v = 0;
                    for (size_t b = 0; b < 4; ++b) v |= static_cast<uint32_t>(byte_at(text, ref.offset + b)) << (b * 8);
                    stack.push_back({Tag::I32, v, 0, 0, false});
                    break;
                }
                case Service::NonAsciiFallback:
                default:
                    throw ir::Error{5, method.token, ins.il, "unsupported non-ASCII comparison fallback", body.fn.origin};
                }
                ++pc;
                break;
            }
            case 0x7au: {
                const auto ex = stack.back();
                stack.pop_back();
                emit(ins.il, 0, &method, "throw");
                outcome.status = 6;
                outcome.fault_method = &method;
                outcome.fault_il = ins.il;
                outcome.reason = "System.ArgumentNullException";
                if (ex.core_literal) outcome.param_name = graph.us_.at(ex.token);
                else if (ex.bits) outcome.param_name = strings.text(static_cast<uint32_t>(ex.bits));
                return false;
            }
            case 0x2au:
                if (body.result != Tag::Void) result = stack.back();
                return true;
            default:
                throw ir::Error{5, method.token, ins.il, "unsupported OperatingSystem instruction", body.fn.origin};
            }
        }
        throw ir::Error{5, method.token, 0, "OperatingSystem fell off end of IL", body.fn.origin};
    }
};

LinkedOs::Outcome LinkedOs::execute(const StringPool& strings, uint32_t platform_id, uint64_t& budget,
                                    uint32_t depth, std::vector<Event>* trace) const {
    if (trace) trace->clear();
    Runner runner{*this, strings, budget, trace, {}};
    std::vector<Runner::Value> args;
    if (takes_platform_) args.push_back({Tag::String, platform_id, 0, 0, false});
    Runner::Value result;
    if (!runner.run(0, args, depth, result)) return runner.outcome;
    runner.outcome.status = 0;
    runner.outcome.value = static_cast<int32_t>(static_cast<uint32_t>(result.bits) != 0 ? 1 : 0);
    return runner.outcome;
}

}  // namespace novaclr::vm::typed
