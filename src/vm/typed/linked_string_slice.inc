struct LinkedStringSlice::Graph final : manifest_il::Program {
    Graph(const Module& core, uint32_t declaration) : Program(core) {
        using manifest_il::Id;
        for (const auto id : {Id::Substring, Id::SubstringRange, Id::Remove, Id::RemoveRange,
                              Id::PadLeft, Id::PadLeftChar, Id::PadRight, Id::PadRightChar}) {
            if (at(id).function.method->token != declaration) continue;
            root = id;
            return;
        }
        throw metadata::ParseError{5, 0, "invalid string slice root"};
    }
};

LinkedStringSlice::LinkedStringSlice(const Module& core, uint32_t declaration)
    : graph_(std::make_shared<Graph>(core, declaration)) {}

const Method& LinkedStringSlice::target() const { return *graph_->at(graph_->root).function.method; }
const Image& LinkedStringSlice::image() const { return *graph_->at(graph_->root).function.origin; }
size_t LinkedStringSlice::bytes() const { return graph_->bytes; }

uint32_t LinkedStringSlice::execute(uint32_t receiver, uint32_t start, uint32_t count, StringPool& strings,
                                    Chars& chars, uint64_t& budget, uint32_t depth,
                                    const LinkedManifest::Trace& trace, const Resource& resource) const {
    const LinkedManifest::Invoke invoke{};
    manifest_il::Context context{strings, chars, budget, invoke, trace, depth};
    context.resource = &resource;
    manifest_il::Args arguments{};
    arguments[0].id = receiver;
    arguments[1].id = start;
    arguments[2].id = count;
    const auto result = graph_->evaluate(graph_->root, arguments, &context, depth);
    if (result.pending) return context.pending.publish(strings);
    manifest_il::require(result.id || !receiver, "null string slice result");
    return result.id;
}
