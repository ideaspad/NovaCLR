// Included by linked_resource.cpp so LinkedVersion compiles without CMakeLists.txt edits.
#include "vm/typed/linked_version.h"

#include "bcl/net10/encoding/utf8.h"
#include "metadata/field_data.h"
#include "metadata/user_string.h"
#include "vm/typed/appdomain.h"
#include "vm/typed/binary.h"
#include "vm/typed/char_span.h"
#include "vm/typed/linked_signature.h"
#include "vm/typed/strings.h"

#include <algorithm>
#include <array>
#include <climits>
#include <set>

namespace novaclr::vm::typed {

#include "vm/typed/linked_version_bind.inc"
#include "vm/typed/linked_version_run.inc"

bool LinkedVersion::candidate(const metadata::MemberIdentity& ref) {
    if (ref.type != "System.Version") return false;
    const auto& n = ref.name;
    // Keep the 8 existing LinkedRecord methods on LinkedRecord (.ctor(), Clone, 6 getters)
    if (n == "Clone" || n == "get_Major" || n == "get_Minor" || n == "get_Build" ||
        n == "get_Revision" || n == "get_MajorRevision" || n == "get_MinorRevision") return false;
    if (n == ".ctor") return ref.signature.size() >= 3 && ref.signature[1] != 0;
    return n == "CompareTo" || n == "Equals" || n == "GetHashCode" ||
           n == "op_Equality" || n == "op_Inequality" ||
           n == "op_LessThan" || n == "op_LessThanOrEqual" ||
           n == "op_GreaterThan" || n == "op_GreaterThanOrEqual" ||
           n == "ToString" || n == "TryFormat" || n == "Parse" || n == "TryParse";
}

std::shared_ptr<const LinkedVersion::Program> LinkedVersion::prepare(const Module& core) {
    return std::make_shared<const Program>(core);
}

uint32_t LinkedVersion::object_override_token(const Program& program, std::string_view name) {
    if (name == "ToString") return program.ver_tostring_0_tok;
    if (name == "Equals") return program.ver_equals_obj_tok;
    if (name == "GetHashCode") return program.ver_get_hash_tok;
    return 0;
}

bool LinkedVersion::standalone_equal(const AppDomainState& domain, uint32_t left, uint32_t right) {
    return domain.version_fields(left) == domain.version_fields(right);
}

uint32_t LinkedVersion::standalone_hash(const AppDomainState& domain, uint32_t id) {
    const auto& v = domain.version_fields(id);
    return ((static_cast<uint32_t>(v[0]) & 15u) << 28) |
           ((static_cast<uint32_t>(v[1]) & 255u) << 20) |
           ((static_cast<uint32_t>(v[2]) & 255u) << 12) |
           (static_cast<uint32_t>(v[3]) & 4095u);
}

LinkedVersion::LinkedVersion(std::shared_ptr<const Program> program, uint32_t declaration,
                             Type receiver, Signature signature)
    : program_(std::move(program)), entry_(declaration), receiver_(receiver),
      signature_(std::move(signature)) {
    version_il::require(program_ && program_->public_entries.count(entry_), "unsupported System.Version method");
}

const Method& LinkedVersion::target() const { return *program_->node(entry_).fn.method; }
const Image& LinkedVersion::image() const { return program_->core->image; }
bool LinkedVersion::constructs() const { return program_->node(entry_).is_version_ctor; }
size_t LinkedVersion::bytes() const { return target().il_size; }
size_t LinkedVersion::program_bytes() const { return program_->total_il_bytes; }

LinkedVersion::Result LinkedVersion::execute(
    AppDomainState& domain, StringPool& strings, Chars& chars, Bytes& bytes,
    const Arg& receiver, const std::vector<Arg>& args, uint64_t& budget, uint32_t depth,
    const LinkedManifest::Trace& trace, const Resource& resource) const {
    using namespace version_il;
    Activation act{*program_, domain, strings, chars, bytes, budget, trace, resource};
    const auto& entry_node = program_->node(entry_);

    const auto to_val = [&](const Arg& a) -> Val {
        switch (a.kind) {
        case Kind::I32: return {Tag::I32, a.bits};
        case Kind::String: return a.bits ? Val{Tag::String, a.bits} : Val{Tag::Empty, 0};
        case Kind::AppDomain: return a.bits ? Val{Tag::Version, a.bits} : Val{Tag::Empty, 0};
        case Kind::Null: return {Tag::Empty, 0};
        case Kind::Object:
            if (!a.bits) return {Tag::Empty, 0};
            return a.is_version ? Val{Tag::Version, a.bits} : Val{Tag::Object, a.bits};
        case Kind::CharSpan:
        case Kind::ReadOnlyCharSpan: {
            BufRef r{};
            if (a.count) {
                r.kind = BufKind::CharSpan;
                r.owner = a.bits;
                r.base_byte = a.index * 2u;
                r.limit_byte = a.count * 2u;
                r.elem_tag = 3;
                r.writable = (a.kind == Kind::CharSpan);
            }
            return {Tag::Span, 0, act.add_span({r, a.count})};
        }
        case Kind::ByteSpan:
        case Kind::ReadOnlyByteSpan: {
            BufRef r{};
            if (a.count) {
                r.kind = BufKind::ByteSpan;
                r.owner = a.bits;
                r.base_byte = a.index;
                r.limit_byte = a.count;
                r.elem_tag = 5;
                r.writable = (a.kind == Kind::ByteSpan);
            }
            return {Tag::Span, 0, act.add_span({r, a.count})};
        }
        default:
            require(false, "unsupported version argument kind");
            return {};
        }
    };

    std::vector<Val> call_args;
    call_args.reserve(entry_node.arg_count);
    uint32_t pending_idx = UINT32_MAX;
    if (entry_node.is_version_ctor) {
        pending_idx = act.add_pending();
        call_args.push_back({Tag::PendingVersion, 0, pending_idx});
    } else if (entry_node.instance) {
        call_args.push_back(to_val(receiver));
    }

    size_t out_int_slot = SIZE_MAX;
    size_t out_ver_slot = SIZE_MAX;
    for (size_t i = 0; i < args.size(); ++i) {
        const auto pk = signature_.parameters.at(i).kind;
        if (pk == Kind::ByRef) {
            out_int_slot = act.slots.size();
            act.slots.push_back({Tag::I32, 0});
            call_args.push_back({Tag::SlotRef, static_cast<uint64_t>(out_int_slot)});
        } else if (pk == Kind::ReferenceAddress) {
            out_ver_slot = act.slots.size();
            act.slots.push_back({Tag::Empty, 0});
            call_args.push_back({Tag::SlotRef, static_cast<uint64_t>(out_ver_slot)});
        } else {
            call_args.push_back(to_val(args[i]));
        }
    }

    const Val ret = act.run(entry_, call_args, 0, 0, depth);
    Result out{};
    if (out_int_slot != SIZE_MAX) {
        out.has_out_int = true;
        out.out_int = static_cast<uint32_t>(act.slots.at(out_int_slot).bits);
    }
    if (out_ver_slot != SIZE_MAX) {
        out.has_out_version = true;
        const Val& ov = act.slots.at(out_ver_slot);
        out.out_version = (ov.tag == Tag::Version) ? static_cast<uint32_t>(ov.bits) : 0u;
    }
    if (entry_node.is_version_ctor) {
        out.kind = Kind::AppDomain;
        out.bits = domain.add_version(act.pending_versions.at(pending_idx));
    } else if (entry_node.has_return) {
        out.kind = signature_.result.kind;
        out.bits = (ret.tag == Tag::Empty) ? 0u : static_cast<uint32_t>(ret.bits);
    }
    return out;
}

}  // namespace novaclr::vm::typed
