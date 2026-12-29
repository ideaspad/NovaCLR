// Included by linked_resource.cpp. Implements LinkedStringFormat.
#include "vm/typed/linked_string_format.h"
#include "vm/typed/char_span.h"
#include "vm/typed/strings.h"
#include "metadata/user_string.h"

#include <algorithm>

namespace novaclr::vm::typed {

#include "vm/typed/linked_string_format_bind.inc"
#include "vm/typed/linked_string_format_run.inc"

std::shared_ptr<const LinkedStringFormat::Program> LinkedStringFormat::prepare(
    const Module& core, InterpHelpers helpers) {
    return std::make_shared<const Program>(core, std::move(helpers));
}

LinkedStringFormat::LinkedStringFormat(std::shared_ptr<const Program> program, uint32_t declaration,
                                       Type receiver, Signature signature,
                                       std::array<uint8_t, 3> type_args)
    : program_(std::move(program)), entry_(declaration), receiver_(receiver),
      signature_(std::move(signature)), type_args_(type_args) {
    strfmt_il::require(program_ != nullptr && program_->public_entries.count(entry_) != 0,
                       "invalid LinkedStringFormat entry");
}

const Method& LinkedStringFormat::target() const {
    return *program_->node(entry_).fn.method;
}

const Image& LinkedStringFormat::image() const {
    return program_->core->image;
}

size_t LinkedStringFormat::bytes() const {
    return program_->node(entry_).fn.method->il_size;
}

size_t LinkedStringFormat::program_bytes() const {
    return program_->total_il_bytes;
}

LinkedStringFormat::Result LinkedStringFormat::execute(
    StringPool& strings, Chars& chars, LinkedInterpolation::NumberStatics& statics,
    const std::map<uint32_t, CompositeObj>& composites, const Arg& receiver,
    const std::vector<Arg>& args, uint64_t& budget, uint32_t depth,
    const LinkedManifest::Trace& trace, const Resource& resource) const {
    Activation act{*program_, strings, chars, statics, composites, budget, trace, resource};
    const auto& entry_node = program_->node(entry_);

    const auto pack_arg = [&](const Arg& a) -> strfmt_il::Val {
        using Val = strfmt_il::Val;
        using VTag = strfmt_il::VTag;
        switch (a.kind) {
        case Kind::String:
            return Val::str(static_cast<uint32_t>(a.bits));
        case Kind::Null:
            return Val::empty();
        case Kind::Object:
            return Val::make_obj(a.obj);
        case Kind::InvariantCulture:
            return Val::provider(static_cast<uint32_t>(a.bits));
        case Kind::CompositeFormat: {
            if (!a.bits) return Val::empty();
            Val v{};
            v.tag = VTag::Composite;
            v.id = static_cast<uint32_t>(a.bits);
            return v;
        }
        case Kind::ObjectArray: {
            if (a.is_null_array) return Val::empty();
            act.obj_bufs.push_back(a.span_objs);
            Val v{};
            v.tag = VTag::ObjArray;
            v.id = static_cast<uint32_t>(act.obj_bufs.size());
            return v;
        }
        case Kind::ReadOnlyObjectSpan: {
            if (a.span_objs.empty()) {
                Val v{};
                v.tag = VTag::ObjSpan;
                return v;
            }
            act.obj_bufs.push_back(a.span_objs);
            Val v{};
            v.tag = VTag::ObjSpan;
            v.id = static_cast<uint32_t>(act.obj_bufs.size());
            v.offset = 0;
            v.count = static_cast<uint32_t>(a.span_objs.size());
            return v;
        }
        case Kind::I32: case Kind::U32: case Kind::Boolean: case Kind::Character:
        case Kind::I8: case Kind::U8: case Kind::I16: case Kind::U16:
            return Val::i32(static_cast<uint32_t>(a.bits));
        case Kind::I64: case Kind::U64:
            return Val::i64(a.bits);
        default:
            act.fail(3, "unsupported String.Format argument kind");
        }
    };

    std::vector<strfmt_il::Val> call_args;
    call_args.reserve(args.size() + (entry_node.instance ? 1u : 0u));
    if (entry_node.instance) call_args.push_back(pack_arg(receiver));
    for (const auto& a : args) call_args.push_back(pack_arg(a));

    strfmt_il::Val ret{};
    try {
        ret = act.run(entry_node, call_args, type_args_, 0, depth);
        act.check(act.leased_tickets.empty(), "unreleased ArrayPool lease in String.Format");
    } catch (...) {
        act.cleanup_leases();
        throw;
    }

    Result out{};
    out.kind = signature_.result.kind;
    if (out.kind == Kind::String) {
        out.bits = act.ensure_string(ret);
    } else if (out.kind == Kind::I32) {
        out.bits = act.as_u32(ret);
    } else if (out.kind == Kind::CompositeFormat) {
        act.check(ret.tag == strfmt_il::VTag::Composite && (ret.id & 0x80000000u) != 0,
                  "expected newly parsed CompositeFormat");
        out.has_composite = true;
        out.composite = std::move(act.get_local_composite(ret.id));
    } else {
        act.fail(3, "unsupported String.Format return kind");
    }
    return out;
}

}  // namespace novaclr::vm::typed
