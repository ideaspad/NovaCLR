#include "vm/typed/linked_path_bind.inc"
#include "vm/typed/linked_path_run.inc"

namespace novaclr::vm::typed {

struct LinkedPath::Graph final : path_il::Graph {
    using path_il::Graph::Graph;
};

LinkedPath::LinkedPath(const Module& core, uint32_t declaration, const Request& request)
    : graph_(std::make_shared<Graph>(core, declaration, request)) {}

LinkedPath::Entry LinkedPath::entry() const { return graph_->request.entry; }
const Method& LinkedPath::target() const { return *graph_->bodies.front().function.method; }
const Image& LinkedPath::image() const { return *graph_->bodies.front().function.origin; }
const Signature& LinkedPath::signature() const { return graph_->request.signature; }
size_t LinkedPath::bytes() const { return graph_->bytes; }

LinkedPath::Output LinkedPath::execute(const std::vector<Input>& inputs, StringPool& strings, Chars& chars,
                                       LinkedInterpolation::NumberStatics& pool_statics,
                                       uint64_t& budget, uint32_t depth, const Trace& trace,
                                       const Resource& resource) const {
    using namespace path_il;
    Run runner{*graph_, inputs, strings, chars, pool_statics, budget, trace, resource};
    std::vector<Val> args;
    args.reserve(inputs.size());
    for (size_t i = 0; i < inputs.size(); ++i) {
        const auto& in = inputs[i];
        Val v{};
        if (in.kind == Kind::String) {
            v = Val::str(in.id);
        } else if (in.kind == Kind::StringArray) {
            v.tag = Tag::StringArray;
            v.id = in.id;
        } else if (in.kind == Kind::ReadOnlyCharSpan) {
            v.tag = Tag::Span;
            v.mem = in.count ? MemKind::InputSpan : MemKind::None;
            v.writable = false;
            v.id = static_cast<uint32_t>(i);
            v.offset = 0;
            v.count = in.count;
        } else if (in.kind == Kind::CharSpan) {
            v.tag = Tag::Span;
            v.mem = in.count ? MemKind::OutputSpan : MemKind::None;
            v.writable = true;
            v.id = static_cast<uint32_t>(i);
            v.offset = 0;
            v.count = in.count;
        } else if (in.kind == Kind::ReadOnlyStringSpan) {
            v.tag = Tag::StringSpan;
            v.id = in.id;
            v.offset = in.index;
            v.count = in.count;
        } else if (in.kind == Kind::ByRef) {
            v.tag = Tag::OutIntRef;
        } else {
            runner.fail(3, "unsupported linked path argument");
        }
        args.push_back(v);
    }

    Val result{};
    try {
        result = runner.run(graph_->bodies.front(), args, depth);
    } catch (...) {
        runner.cleanup_leases();
        throw;
    }
    runner.check(runner.leased_tickets.empty(), "unreleased ArrayPool lease in path");
    runner.check(!runner.has_pending, "unpublished pending string in path");

    Output out{};
    out.chars_written = runner.out_chars_written;
    const auto result_kind = graph_->request.signature.result.kind;
    if (result_kind == Kind::ReadOnlyCharSpan) {
        runner.check(result.tag == Tag::Span || result.tag == Tag::Empty, "expected ReadOnlySpan<char> result");
        if (result.tag == Tag::Empty || result.mem == MemKind::None || !result.count) {
            out.empty_span = true;
        } else {
            runner.check(result.mem == MemKind::InputSpan, "path returned non-input span");
            out.value = result.id;
            out.offset = result.offset;
            out.count = result.count;
        }
    } else if (result_kind == Kind::String) {
        if (result.tag == Tag::Empty) {
            out.value = 0;
        } else {
            runner.check(result.tag == Tag::String && !result.pending, "expected String result");
            out.value = result.id;
        }
    } else if (result_kind == Kind::I32) {
        runner.check(result.tag == Tag::Int, "expected I32 result");
        out.value = static_cast<uint32_t>(result.bits);
    } else {
        runner.fail(3, "unsupported linked path result kind");
    }
    return out;
}

}  // namespace novaclr::vm::typed
