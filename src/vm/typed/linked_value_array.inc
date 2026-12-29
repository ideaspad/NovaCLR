// Reuse the verified Array.Copy and Array.Clear programs. The same call site
// can receive either layout through System.Array, so prove both branches.
struct LinkedValueArray::Graph {
    using Move = LinkedListItem::ArrayMove;
    using Tag = Move::Tag;
    Move move;
    Move::Op entry = Move::Copy;

    // ArrayViews and ValuePool allocate independent IDs. Keep the chosen
    // descriptor owner through every CoreLib bounds load. No pointer to an
    // element or to a movable shape record crosses a safepoint.
    struct QueryHeader {
        uint32_t owner, type, rank;
        int32_t length;
        const ArrayViews* views;
        const StructMatrices* records;

        int32_t word(uint32_t index) const {
            return views ? views->matrix_header_word(owner, index) : records->matrix_header_word(owner, index);
        }
    };

#include "vm/typed/linked_reference_copy.inc"
    ReferenceCopy program;
    const Function* query = nullptr;

    interp::Result dimension(Storage& storage, const QueryHeader& header, int32_t index,
                             const interp::Options& options, LinkedListItem::Trace* events,
                             const std::u16string*& message, MatrixError* error) const {
        require(query && header.owner && header.type && header.rank && header.rank <= 32 && header.length >= 0 &&
                bool(header.views) != bool(header.records), "invalid matrix dimension query");
        message = nullptr;
        if (error) *error = {};
        Move::Endpoint endpoint;
        endpoint.id = header.owner;
        endpoint.rank = header.rank;
        interp::Result result;
        Move::Execution run{move, nullptr, nullptr, endpoint, endpoint, result, options, events};
        run.matrix_error = error;
        const std::u16string* pending = nullptr;
        program.dimension(run, *query, storage, header, index, pending);
        if (result.status == 6) message = pending;
        return result;
    }

    static bool transfer_layout(const ValueLayout& layout) {
        if (!layout.array_storage()) return false;
        const auto& shape = layout.descriptor();
        if (!shape.size_bytes || shape.size_bytes > UINT16_MAX) return false;
        if (shape.reference_offsets.empty()) return layout.numeric_storage();
        constexpr auto width = sizeof(gc::RefSlot);
        return shape.size_bytes % width == 0 &&
            std::all_of(shape.reference_offsets.begin(), shape.reference_offsets.end(), [&](uint32_t offset) {
                return offset % width == 0 && offset <= shape.size_bytes - width;
            });
    }

    // Keep the signed arguments for CoreLib. A separate 64-bit proof limits
    // every write to the owner's linear range, even when IL subtracts a
    // negative first lower bound or crosses a row boundary.
    interp::Result clear(Storage& storage, const Move::Endpoint& target, bool references, int32_t index,
                         int32_t count, const interp::Options& options, LinkedListItem::Trace* events,
                         const std::u16string** message, MatrixError* error) const {
        require((entry == Move::Clear || entry == Move::ClearRange) && target.rank && target.rank <= 32 &&
                target.stride && (target.objects || target.page || target.tracked), "invalid matrix clear owner");
        if (message) *message = nullptr;
        if (error) *error = {};
        const auto size = target.size(nullptr);
        const auto offset = entry == Move::Clear ? 0 : static_cast<int64_t>(index) - target.lower;
        require(size <= INT32_MAX && (entry != Move::Clear || count == static_cast<int32_t>(size)),
                "invalid whole matrix extent");
        interp::Result result;
        Move::Execution run{move, nullptr, nullptr, target, target, result, options, events};
        run.references = references;
        run.invalid_matrix = offset < 0 || offset > static_cast<int64_t>(size) || count < 0 ||
                             count > static_cast<int64_t>(size) - offset;
        const std::u16string* pending = nullptr;
        MatrixError details;
        Move::Execution::IndexConstructor constructor;
        if (run.invalid_matrix) {
            constructor = [&](const Function& fn, const Instruction& ins, uint32_t depth) {
                program.construct_index(run, storage, fn, ins, depth, pending, details);
            };
            run.index_constructor = &constructor;
        } else {
            run.first = run.last = static_cast<size_t>(offset) * target.stride;
            run.length = static_cast<size_t>(count) * target.stride;
        }
        run.run(entry, 1, arguments(index, index, count));
        require(!run.invalid_matrix || result.status, "invalid matrix clear returned");
        if (result.status == 6) {
            require(run.invalid_matrix && pending && !run.moved && !run.stores,
                    "matrix range fault after a store");
            if (message) *message = pending;
            if (error) *error = std::move(details);
        }
        return result;
    }

    Move::Args arguments(uint32_t first, uint32_t last, uint32_t count) const {
        if (entry == Move::Clear || entry == Move::ClearRange)
            return {{{Tag::Array}, {Tag::Dst, last}, {Tag::Count, count}}};
        if (entry == Move::Prefix)
            return {{{Tag::Array}, {Tag::Array, 1}, {Tag::Count, count}}};
        return {{{Tag::Array}, {Tag::Src, first}, {Tag::Array, 1}, {Tag::Dst, last}, {Tag::Count, count}}};
    }

    Graph(const Module& core, const Method& method) {
        const auto owner = core.owners.at(method.token);
        if (method.name == "get_Length" || method.name == "get_LongLength" || method.name == "get_Rank" ||
            method.name == "GetLength" || method.name == "GetLongLength" ||
            method.name == "GetLowerBound" || method.name == "GetUpperBound") {
            require(&definition(core, method.token) == &method &&
                    LinkedListItem::Run::system_type(core, owner, "Array"), "invalid array dimension definition");
            Move::Binder binder(move, core);
            ReferenceCopy::Binder loader{program, core, binder, core.tables, true};
            loader.bind_target(method, {}, method.token);
            const auto selected = program.bodies.find(method.token);
            require(selected != program.bodies.end() && selected->second.method == &method &&
                    // Indexed queries bind the rank message and the
                    // constructor's default resource on its null branch.
                    program.resources.size() == 2u * method.parameter_count,
                    "incomplete array dimension entry");
            query = &selected->second;
            return;
        }
        if (method.name == "CopyTo") {
            require(&definition(core, method.token) == &method && LinkedListItem::Run::system_type(core, owner, "Array") &&
                    method.parameter_count == 2, "invalid CopyTo definition");
            Move::Binder binder(move, core);
            program.bind(core, move, binder, entry, &method);
            return;
        }
        const bool constrained = method.name == "ConstrainedCopy" && method.parameter_count == 5;
        const bool copy = method.name == "Copy" || constrained;
        require(&definition(core, method.token) == &method && LinkedListItem::Run::system_type(core, owner, "Array") &&
                method.flags == 0x96 && !method.impl_flags && !method.calling_convention &&
                (copy ? method.parameter_count == 3 || method.parameter_count == 5 :
                        method.name == "Clear" && (method.parameter_count == 1 || method.parameter_count == 3)),
                "invalid array transfer definition");
        const auto signature = metadata::MethodSignatureReader(core.pe, core.tables).read(method.token);
        const auto& args = signature.signature.children;
        require(!signature.generic_arity && args.size() == method.parameter_count + 1u &&
                args[0].kind == E::Void, "invalid array entry return type");
        for (size_t i = 1; i < args.size(); ++i) {
            const auto& slot = args[i];
            require((i == 1 || (copy && i == args.size() / 2))
                    ? slot.kind == E::Class && slot.type_token == owner : slot.kind == E::I4,
                    "invalid array entry argument type");
        }
        entry = constrained ? Move::Constrained : copy ? (method.parameter_count == 3 ? Move::Prefix : Move::Copy) :
                       (method.parameter_count == 1 ? Move::Clear : Move::ClearRange);
        Move::Binder binder(move, core);
        binder.body(entry, method);
        if (constrained) {
            program.bind(core, move, binder, entry);
            return;
        }
        const interp::Options options;
        interp::Result result;
        Move::Execution run{move, &binder, nullptr, {}, {}, result, options, nullptr};
        run.run(entry, 1, arguments(0, 0, 0));
        require(!result.status, "invalid array transfer program");
        for (auto op : {Move::Length, Move::Contains, Move::Alignment})
            require(move.bodies.at(op).method, "missing array transfer dependency");
        if (copy) {
            for (auto op : {Move::Same, Move::Vector, Move::Move, Move::Pin})
                require(move.bodies.at(op).method, "missing array copy dependency");
        } else {
            require(move.bodies[Move::Wipe].method && move.bodies[Move::ZeroPin].method &&
                    move.bodies[entry == Move::Clear ? Move::ArrayData : Move::Vector].method,
                    "missing array clear dependency");
        }
        Move::Execution tracked{move, &binder, nullptr, {}, {}, result, options, nullptr};
        tracked.references = true;
        tracked.run(entry, 1, arguments(0, 0, 0));
        require(!result.status && (copy ? move.bodies[Move::Bulk].method && move.bodies[Move::Batch].method :
                                           move.bodies[Move::ClearRefs].method != nullptr),
                "missing tracked transfer dependency");
        if (copy) program.bind(core, move, binder, entry);
        if (entry == Move::ClearRange) {
            // Exercise the managed path that steps over a variable-bound
            // header. The descriptor presented here owns no GC slots.
            Move::Execution bounded{move, &binder, nullptr, {}, {}, result, options, nullptr};
            bounded.references = true;
            bounded.source.rank = bounded.destination.rank = 2;
            bounded.source.lower = bounded.destination.lower = -1;
            bounded.run(entry, 1, arguments(UINT32_MAX, UINT32_MAX, 0));
            require(!result.status && move.bodies[Move::MatrixRank].method, "missing matrix rank projection");
            // Bind the exception edge independently of every success path.
            interp::Result fault;
            Move::Execution invalid{move, &binder, nullptr, {}, {}, fault, options, nullptr};
            invalid.references = true;
            invalid.run(entry, 1, arguments(UINT32_MAX, UINT32_MAX, 0));
            const auto& helper = move.bodies[Move::ThrowIndex];
            require(fault.status == 6 && fault.method == helper.method && helper.code.size() == 2 &&
                    helper.code.front().op == 0x73 && helper.code.back().op == 0x7a,
                    "missing clear range exception");
            const auto token = helper.code.front().operand;
            const auto& ctor = move.edges.at(token);
            require(ctor.op == Move::IndexCtor && ctor.method && ctor.method->token == token,
                    "wrong clear range constructor");
            ReferenceCopy::Binder loader{program, core, binder, core.tables, true};
            loader.bind_target(*ctor.method, {}, token);
            require(program.bodies.count(token) && program.resources.size() == 1,
                    "missing clear range constructor dependency");
        }
    }
};

LinkedValueArray::LinkedValueArray(const Module& core, const Method& target)
    : graph_(std::make_shared<Graph>(core, target)) {}

const Image& LinkedValueArray::image() const {
    if (graph_->program.copy_to) return *graph_->program.copy_to->origin;
    return graph_->query ? *graph_->query->origin : *graph_->move.bodies.at(graph_->entry).origin;
}
const Method& LinkedValueArray::target() const {
    if (graph_->program.copy_to) return *graph_->program.copy_to->method;
    return graph_->query ? *graph_->query->method : *graph_->move.bodies.at(graph_->entry).method;
}
size_t LinkedValueArray::bytes() const { return graph_->move.bytes() + graph_->program.bytes(); }

bool LinkedValueArray::accepts(const ValuePool& pool, const StructMatrices& matrices,
                               uint32_t source, int32_t first, uint32_t destination, int32_t last,
                               int32_t count) const {
    // Reject before dispatch, preserving the old typed handler for CopyImpl,
    // nonzero bounds, nulls and mismatched types.
    if (graph_->query || graph_->program.copy_to || graph_->entry == Graph::Move::Constrained ||
        !source || !destination ||
        sizeof(uintptr_t) != 8 || first < 0 || last < 0 || count < 0 ||
        struct_matrix_rank(matrices.type(pool, source)) || struct_matrix_rank(matrices.type(pool, destination)))
        return false;
    const auto& from = pool.array(source);
    const auto& to = pool.array(destination);
    if (from.layout != to.layout ||
        first > from.length || count > from.length - first || last > to.length || count > to.length - last)
        return false;
    return Graph::transfer_layout(*from.layout);
}

interp::Result LinkedValueArray::run(ValuePool& pool, uint32_t source, int32_t first, uint32_t destination,
                                     int32_t last, int32_t count, const interp::Options& options,
                                     LinkedListItem::Trace* events) const {
    using Move = Graph::Move;
    const auto& from = pool.array(source);
    const auto& to = pool.array(destination);
    const size_t stride = from.layout->descriptor().size_bytes;
    interp::Result result;
    Move::Execution run{graph_->move, nullptr, nullptr, {}, {}, result, options, events};
    run.source.stride = run.destination.stride = stride;
    require(from.layout == to.layout && from.layout->array_storage() && stride && stride <= UINT16_MAX &&
            pool.pages_.at(from.page).size() == stride * from.length &&
            pool.pages_.at(to.page).size() == stride * to.length &&
            first >= 0 && last >= 0 && count >= 0 && first <= from.length && count <= from.length - first &&
            last <= to.length && count <= to.length - last, "invalid value page transfer");
    run.references = !from.layout->descriptor().reference_offsets.empty();
    if (run.references) {
        // No page borrow survives a GC poll on the barrier path. Reacquire
        // both projections from their original array IDs for each service.
        run.source.tracked = run.destination.tracked = &pool;
        run.source.id = source;
        run.destination.id = destination;
    } else {
        require(from.layout->numeric_storage(), "invalid untracked array layout");
        run.source.page = &pool.pages_.at(from.page);
        run.destination.page = &pool.pages_.at(to.page);
    }
    run.first = stride * first;
    run.last = stride * last;
    run.length = stride * count;
    run.run(graph_->entry, 1, graph_->arguments(first, last, count));
    return result;
}

interp::Result LinkedValueArray::dimension(Storage& storage, const ArrayViews& views, uint32_t id, int32_t index,
                                          const interp::Options& options, LinkedListItem::Trace* events,
                                          const std::u16string*& message, MatrixError* error) const {
    const auto rank = views.matrix_rank(id);
    require(graph_->query && rank, "invalid matrix dimension query");
    const Graph::QueryHeader header{id, views.matrix_identity(storage, id), rank, views.matrix_length(storage, id),
                                    &views, nullptr};
    return graph_->dimension(storage, header, index, options, events, message, error);
}

interp::Result LinkedValueArray::dimension(Storage& storage, const ValuePool& pool, const StructMatrices& matrices,
                                          uint32_t id, int32_t index, const interp::Options& options,
                                          LinkedListItem::Trace* events, const std::u16string*& message,
                                          MatrixError* error) const {
    const auto type = matrices.type(pool, id);
    const auto rank = struct_matrix_rank(type);
    require(graph_->query && rank && struct_element_token(type) == pool.array_element_type(id),
            "invalid struct matrix dimension query");
    const Graph::QueryHeader header{id, type.token, rank, pool.array_length(id), nullptr, &matrices};
    return graph_->dimension(storage, header, index, options, events, message, error);
}

bool LinkedValueArray::accepts_mixed(const StructArrayBoxes& boxes, const StructMatrices& matrices, bool boxing,
                                     uint32_t source, int32_t first, uint32_t destination, int32_t last,
                                     int32_t count) const {
    using Move = Graph::Move;
    if (graph_->program.copy_to || sizeof(uintptr_t) != 8 || !boxes.local() || !source || !destination ||
        source == destination ||
        first < 0 || last < 0 || count < 0 ||
        (graph_->entry != Move::Copy && graph_->entry != Move::Prefix && graph_->entry != Move::Constrained) ||
        (graph_->entry == Move::Prefix && (first || last))) return false;
    const auto& pool = boxes.pool_;
    const auto& storage = boxes.storage_;
    const auto values = boxing ? source : destination;
    const auto refs = boxing ? destination : source;
    if (!storage.local_object_vector(refs) || storage.type(refs) ||
        struct_matrix_rank(matrices.type(pool, values))) return false;
    const auto& array = pool.array(values);
    const auto& layout = array.layout->descriptor();
    const auto size = layout.size_bytes;
    const auto index = boxing ? first : last;
    const auto offset = boxing ? last : first;
    const auto length = storage.length(refs);
    if (!array.layout->array_storage() || !size || size > UINT16_MAX || layout.token >> 24 != 2 ||
        index > array.length || count > array.length - index || offset > length || count > length - offset ||
        pool.pages_.at(array.page).size() != size_t(size) * array.length) return false;
    if (layout.reference_offsets.empty()) return array.layout->numeric_storage();
    constexpr auto word = sizeof(gc::RefSlot);
    return size % word == 0 &&
        std::all_of(layout.reference_offsets.begin(), layout.reference_offsets.end(), [&](uint32_t at) {
            return at % word == 0 && at <= size - word;
        });
}

interp::Result LinkedValueArray::run_mixed(StructArrayBoxes& boxes, const StructMatrices& matrices, bool boxing,
                                           uint32_t source, int32_t first, uint32_t destination, int32_t last,
                                           int32_t count, const interp::Options& options,
                                           LinkedListItem::Trace* events, const std::u16string*& message) const {
    using Move = Graph::Move;
    require(accepts_mixed(boxes, matrices, boxing, source, first, destination, last, count),
            "invalid mixed value array transfer");
    interp::Result result;
    Move::Execution run{graph_->move, nullptr, nullptr, {}, {}, result, options, events};
    run.source.id = source;
    run.destination.id = destination;
    auto& values = boxing ? run.source : run.destination;
    auto& refs = boxing ? run.destination : run.source;
    values.tracked = &boxes.pool_;
    values.stride = boxes.pool_.array(values.id).layout->descriptor().size_bytes;
    refs.objects = &boxes.storage_;
    refs.stride = sizeof(gc::RefSlot);
    run.references = true;
    run.first = first * run.source.stride;
    run.last = last * run.destination.stride;
    run.length = count * refs.stride;
    graph_->program.run(run, graph_->entry, first, last, count, message, &boxes);
    return result;
}

bool LinkedValueArray::accepts_clear(const ValuePool& pool, const StructMatrices& matrices, uint32_t id) const {
    using Move = Graph::Move;
    return !graph_->query && sizeof(uintptr_t) == 8 && id &&
           (graph_->entry == Move::Clear || graph_->entry == Move::ClearRange) &&
           struct_matrix_rank(matrices.type(pool, id)) && Graph::transfer_layout(*pool.array(id).layout);
}

interp::Result LinkedValueArray::clear_matrix(Storage& storage, ValuePool& pool, const StructMatrices& matrices,
                                             uint32_t id, int32_t index, int32_t count,
                                             const interp::Options& options, LinkedListItem::Trace* events,
                                             const std::u16string** message, MatrixError* error) const {
    require(accepts_clear(pool, matrices, id), "invalid value matrix clear");
    const auto& value = pool.array(id);
    const auto& shape = value.layout->descriptor();
    Graph::Move::Endpoint target;
    target.rank = struct_matrix_rank(matrices.type(pool, id));
    target.lower = matrices.matrix_header_word(id, target.rank);
    target.id = id;
    target.stride = shape.size_bytes;
    require(pool.pages_.at(value.page).size() == target.stride * value.length,
            "invalid value matrix page");
    const bool tracked = !shape.reference_offsets.empty();
    // A tracked element can have several reference and non-reference words.
    // ClearWithReferences resolves each stind.i through ValuePool by owner.
    if (tracked) target.tracked = &pool;
    else target.page = &pool.pages_.at(value.page);
    return graph_->clear(storage, target, tracked, index, count, options, events, message, error);
}

bool LinkedValueArray::accepts_matrix(const Storage& storage, const ArrayViews& views, uint32_t source,
                                      int32_t first, uint32_t destination, int32_t last, int32_t count) const {
    using Move = Graph::Move;
    if (graph_->query || graph_->program.copy_to || sizeof(uintptr_t) != 8 ||
        !views.matrix_rank(source) || !views.matrix_rank(destination)) return false;
    const auto element = views.element_kind(source);
    if (element != views.element_kind(destination)) return false;
    if (element == Kind::Object) {
        if (!storage.local_object_vector(views.matrix_root(source)) ||
            !storage.local_object_vector(views.matrix_root(destination))) return false;
    } else if (element == Kind::I32) {
        if (!storage.local_i32_vector(views.matrix_root(source)) ||
            !storage.local_i32_vector(views.matrix_root(destination))) return false;
    } else if (element != Kind::I64 && element != Kind::U64) return false;
    if (graph_->entry == Move::Clear || graph_->entry == Move::ClearRange)
        return source == destination && first == last;
    // Numeric matrices have the complete CopyImpl argument guards.
    // Keep their original signed indices, including negatives. The separate
    // byte extent is published only after both owners have been checked.
    if (element != Kind::Object) return true;
    if (views.matrix_rank(source) != views.matrix_rank(destination) || count < 0) return false;
    const auto offset = [&](uint32_t id, int32_t index) -> int64_t {
        return graph_->entry == Move::Prefix ? 0 : static_cast<int64_t>(index) - views.first_lower_bound(id);
    };
    const auto start = offset(source, first);
    if (start < 0 || start + count > views.matrix_length(storage, source)) return false;
    const auto end = offset(destination, last);
    return end >= 0 && end + count <= views.matrix_length(storage, destination);
}

interp::Result LinkedValueArray::copy_to(Storage& storage, uint32_t source, const ArrayViews* source_view,
                                        uint32_t destination, const ArrayViews* destination_view,
                                        uint64_t index, const interp::Options& options,
                                        LinkedListItem::Trace* events, const std::u16string*& message,
                                        MatrixError* error) const {
    using Move = Graph::Move;
    require(graph_->program.copy_to && source && sizeof(uintptr_t) == 8, "invalid reference CopyTo");
    constexpr size_t stride = sizeof(gc::RefSlot);
    const auto endpoint = [&](uint32_t id, const ArrayViews* view) {
        Move::Endpoint value;
        value.objects = &storage;
        value.stride = stride;
        if (id && view) {
            value.rank = view->matrix_rank(id);
            require(value.rank && view->element_kind(id) == Kind::Object, "invalid reference view");
            value.lower = view->first_lower_bound(id);
            id = view->matrix_root(id);
            require(id, "missing reference view owner");
        }
        require(!id || storage.local_object_vector(id), "invalid reference array");
        value.id = id;
        return value;
    };
    message = nullptr;
    if (error) *error = {};
    interp::Result result;
    Move::Execution run{graph_->move, nullptr, nullptr, endpoint(source, source_view),
                        endpoint(destination, destination_view), result, options, events};
    run.references = true;
    run.matrix_error = error;
    // Authorize only the flattened interval the managed code may write.
    // Leave index conversion and exception precedence to both CopyTo bodies.
    const auto count = storage.length(run.source.id);
    const auto narrow = interp::signed_bits(static_cast<uint32_t>(index));
    const auto offset = int64_t{narrow} - run.destination.lower;
    run.invalid_matrix = !run.destination.id || run.destination.rank > 1 || run.source.rank > 1 ||
                         (graph_->program.wide_index && static_cast<uint64_t>(narrow) != index) ||
                         offset < 0 || offset + count > storage.length(run.destination.id);
    if (!run.invalid_matrix) {
        run.last = static_cast<size_t>(offset) * stride;
        run.length = static_cast<size_t>(count) * stride;
    }
    graph_->program.run(run, graph_->entry, 0, index, count, message);
    require(!run.invalid_matrix || result.status, "invalid CopyTo returned");
    return result;
}

interp::Result LinkedValueArray::run_matrix(Storage& storage, ArrayViews& views, uint32_t source,
                                            int32_t first, uint32_t destination, int32_t last, int32_t count,
                                            const interp::Options& options, LinkedListItem::Trace* events,
                                            const std::u16string** message, MatrixError* error) const {
    using Move = Graph::Move;
    require(accepts_matrix(storage, views, source, first, destination, last, count), "invalid matrix transfer");
    // Budget and depth failures must not expose a box from an earlier call.
    if (error) *error = {};
    const auto element = views.element_kind(source);
    const bool references = element == Kind::Object;
    const size_t stride = references ? sizeof(gc::RefSlot) :
                          element == Kind::I32 ? sizeof(int32_t) : sizeof(uint64_t);
    const auto endpoint = [&](uint32_t id) {
        Move::Endpoint result;
        result.rank = views.matrix_rank(id);
        result.lower = views.first_lower_bound(id);
        result.id = references ? views.matrix_root(id) : id;
        if (!references) result.numeric = &views;
        result.stride = stride;
        result.objects = &storage;
        return result;
    };
    if (graph_->entry == Move::Clear || graph_->entry == Move::ClearRange)
        return graph_->clear(storage, endpoint(destination), references, last, count, options, events, message, error);
    interp::Result result;
    Move::Execution run{graph_->move, nullptr, nullptr, endpoint(source), endpoint(destination), result,
                        options, events};
    run.references = references;
    // Preserve the unadjusted indices for the managed CopyImpl checks.
    // The byte limits guard every GC barrier and untracked intrinsic.
    const auto start = graph_->entry == Move::Prefix ? 0 : static_cast<int64_t>(first) - run.source.lower;
    const auto end = graph_->entry == Move::Prefix ? 0 : static_cast<int64_t>(last) - run.destination.lower;
    run.invalid_matrix = run.source.rank != run.destination.rank || count < 0 ||
                         start < 0 || start + count > views.matrix_length(storage, source) ||
                         end < 0 || end + count > views.matrix_length(storage, destination);
    run.matrix_error = error;
    if (!run.invalid_matrix) {
        run.first = static_cast<size_t>(start) * stride;
        run.last = static_cast<size_t>(end) * stride;
        run.length = static_cast<size_t>(count) * stride;
    }
    const std::u16string* text = nullptr;
    graph_->program.run(run, graph_->entry, first, last, count, text);
    require(!run.invalid_matrix || result.status, "invalid matrix copy returned");
    if (message) *message = text;
    return result;
}

bool LinkedValueArray::accepts(const Storage& storage, uint32_t source, int32_t first, uint32_t destination,
                               int32_t last, int32_t count) const {
    // Compare allocation identities, also when both arguments arrived via
    // object[] or System.Array. Different element types require CopyImpl.
    if (graph_->query || sizeof(uintptr_t) != 8) return false;
    const bool from = storage.local_object_vector(source);
    const bool to = storage.local_object_vector(destination);
    if (graph_->program.copy_to)
        return from && to && first == 0 && count == storage.length(source);
    if (!from || !to) {
        if (from == to || !storage.local_i32_vector(from ? destination : source) ||
            graph_->entry == Graph::Move::Clear || graph_->entry == Graph::Move::ClearRange) return false;
    }
    if (graph_->entry == Graph::Move::ClearRange) return source == destination && first == last;
    return first >= 0 && last >= 0 && count >= 0 &&
           first <= storage.length(source) && count <= storage.length(source) - first &&
           last <= storage.length(destination) && count <= storage.length(destination) - last;
}

interp::Result LinkedValueArray::run(Storage& storage, uint32_t source, int32_t first, uint32_t destination,
                                     int32_t last, int32_t count, const interp::Options& options,
                                     LinkedListItem::Trace* events, const std::u16string*& message,
                                     MatrixError* details) const {
    using Move = Graph::Move;
    require(accepts(storage, source, first, destination, last, count), "invalid object array transfer");
    if (graph_->program.copy_to) {
        const auto index = graph_->program.wide_index ? static_cast<uint64_t>(last) : static_cast<uint32_t>(last);
        return copy_to(storage, source, nullptr, destination, nullptr, index, options, events, message, details);
    }
    constexpr size_t stride = sizeof(gc::RefSlot);
    interp::Result result;
    Move::Execution run{graph_->move, nullptr, nullptr, {}, {}, result, options, events};
    run.references = true;
    run.source.stride = storage.local_object_vector(source) ? stride : sizeof(int32_t);
    run.destination.stride = storage.local_object_vector(destination) ? stride : sizeof(int32_t);
    run.source.objects = run.destination.objects = &storage;
    run.source.id = source;
    run.destination.id = destination;
    run.first = first * run.source.stride;
    run.last = last * run.destination.stride;
    // Count progress in bytes of the reference side. The value side uses
    // its own physical width for each validated element access.
    run.length = count * stride;
    if (graph_->entry == Move::Constrained || run.source.stride != run.destination.stride ||
        storage.type(source) != storage.type(destination))
        graph_->program.run(run, graph_->entry, first, last, count, message);
    else
        run.run(graph_->entry, 1, graph_->arguments(first, last, count));
    return result;
}
