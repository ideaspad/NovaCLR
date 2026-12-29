    // Byrefs carry an ordinal and a UTF-16 offset. On reads, array 0
    // designates the output and positive ordinals are GetChunks positions.
    // On appends, 0 is the input and 1/2 are the original and staged tails.
    struct Reference { uint32_t array = 0, offset = 0; };
    struct View { uint32_t reference = 0, length = 0; };
    std::vector<Reference> references{};
    std::vector<View> views{};
    static constexpr uint32_t output_array = UINT32_MAX;
    uint32_t chunks = 0;
    static constexpr uint32_t input_array = 3;
    std::u16string_view window{};
    std::u16string staged{};
    uint32_t source_text = 0, native_value = 0;
    // InternalSubString uses ordinal 1 for immutable input, 0 for the new
    // object. Require a complete transfer before publishing the latter.
    uint32_t slice_start = 0, slice_length = 0;
    bool transferred = false;
    bool rebuilding = false;
    uint32_t retained = 0;
    bool reading_mode = false;
    bool returning_text = false;
    bool text_only_mode = false;
    bool insert_dirty = false;
    bool self_appended = false;
    char16_t char_storage = 0;
    uint32_t out_chunk = 0, out_index = 0;
    uint32_t source_builder = 0, source_chunks = 0;
    static constexpr uint32_t source_builder_ref = 0x10000u;
    static constexpr uint32_t insert_input_array = 0x20000u;
    struct ChunkNode {
        uint32_t prev = 0, length = 0, offset = 0, capacity = 0, maximum = 0;
        std::u16string chars;
        bool loaded = false;
        bool chars_loaded = false;
    };
    std::vector<ChunkNode> chunk_nodes{};
    std::vector<std::pair<uint32_t, std::u16string>> replace_chunks{};

    bool is_reading() const { return reading_mode || plan.reading(); }
    bool is_returning_text() const { return returning_text || plan.returns_text(); }
    bool is_replacing() const { return !text_only_mode && !reading_mode && plan.replacing(); }
    bool is_inserting() const { return !text_only_mode && !reading_mode && plan.inserting(); }
    bool is_appending_memory() const { return !text_only_mode && !reading_mode && plan.appending_memory(); }
    bool is_appending_builder() const { return !text_only_mode && !reading_mode && plan.appending_builder(); }
    uint32_t active_input_array() const { return is_inserting() ? insert_input_array : input_array; }

    static void valid(bool ok) {
        if (!ok) throw StorageError{3, "invalid builder interior reference"};
    }
    ChunkNode& chunk_node(uint32_t chunk_id) {
        valid(chunk_id && chunk_id <= chunks + (replacement ? 1u : 0u));
        if (chunk_nodes.size() <= chunks + 1) chunk_nodes.resize(chunks + 2);
        auto& node = chunk_nodes[chunk_id];
        if (!node.loaded) {
            valid(chunk_id <= chunks);
            const auto layout = storage->chunk_layout(receiver, chunk_id);
            node.prev = chunk_id - 1;
            node.length = layout.length;
            node.offset = layout.offset;
            node.capacity = layout.capacity;
            node.maximum = layout.maximum;
            node.loaded = true;
        }
        return node;
    }
    std::u16string& chunk_chars(uint32_t chunk_id) {
        auto& node = chunk_node(chunk_id);
        if (!node.chars_loaded) {
            valid(chunk_id <= chunks);
            node.chars.assign(node.capacity, 0);
            const auto existing = storage->chunk(receiver, chunk_id);
            if (!existing.empty()) std::copy_n(existing.data(), existing.size(), node.chars.data());
            node.chars_loaded = true;
        }
        return node.chars;
    }
    char16_t replace_char(uint32_t chunk_id, uint32_t offset) const {
        valid(chunk_id && chunk_id <= chunks);
        const auto layout = storage->chunk_layout(receiver, chunk_id);
        valid(offset < layout.length);
        for (const auto& entry : replace_chunks)
            if (entry.first == chunk_id) return entry.second[offset];
        return storage->chunk(receiver, chunk_id)[offset];
    }
    void stage_replace_char(uint32_t chunk_id, uint32_t offset, char16_t ch) {
        valid(chunk_id && chunk_id <= chunks);
        const auto layout = storage->chunk_layout(receiver, chunk_id);
        valid(offset < layout.length);
        for (auto& entry : replace_chunks) {
            if (entry.first == chunk_id) {
                entry.second[offset] = ch;
                return;
            }
        }
        const auto existing = storage->chunk(receiver, chunk_id);
        std::u16string text_copy(existing.begin(), existing.end());
        text_copy[offset] = ch;
        replace_chunks.emplace_back(chunk_id, std::move(text_copy));
    }
    std::u16string_view input_units() const {
        if (!text_only_mode && plan.borrowed()) return window;
        valid(source_text != 0);
        return strings->text(source_text);
    }
    uint32_t limit(uint32_t array) const {
        if (plan.root == InternalSlice) {
            valid(array <= 1 && (array || source_text));
            return static_cast<uint32_t>(array ? strings->text(receiver).size() : staged.size());
        }
        if (plan.projection() || (is_appending_memory() && !array)) {
            valid(bounds && !array);
            return bounds->extent;
        }
        if (is_reading() || is_replacing()) {
            if (!array) return static_cast<uint32_t>(is_returning_text() ? staged.size() : window.size());
            valid(array <= chunks);
            return storage->chunk_layout(receiver, array).capacity;
        }
        if (is_inserting()) {
            if (!array) return static_cast<uint32_t>(input_units().size());
            if (array < chunk_nodes.size() && chunk_nodes[array].loaded) return chunk_nodes[array].capacity;
            valid(array <= chunks);
            return storage->chunk_layout(receiver, array).capacity;
        }
        if (plan.resizing() && array > 2) {
            valid(array - 2 < chunks);
            return storage->chunk_layout(receiver, array - 2).capacity;
        }
        if (!array) return static_cast<uint32_t>(input_units().size());
        valid(array == 1 || (array == 2 && replacement));
        return array == 1 ? extent : replacement;
    }
    uint32_t borrow(uint32_t array, uint32_t at = 0) {
        const size_t cap = is_inserting() ? std::max<size_t>(65536ull, 32ull + chunks * 4ull) : 32ull + chunks * 4ull;
        valid(at <= limit(array) && references.size() < cap);
        references.push_back({array, at});
        return static_cast<uint32_t>(references.size());
    }
    Reference access(uint32_t key, uint32_t count) const {
        valid(key && key <= references.size());
        const auto value = references[key - 1];
        const auto size = limit(value.array);
        valid(value.offset <= size && count <= size - value.offset);
        return value;
    }
    uint32_t advance(uint32_t key, uint32_t count) {
        const auto base = access(key, count);
        return borrow(base.array, base.offset + count);
    }
    uint32_t new_view() {
        const size_t cap = is_inserting() ? std::max<size_t>(65536ull, 16ull + chunks * 2ull) : 16ull + chunks * 2ull;
        valid(views.size() < cap);
        views.emplace_back();
        return static_cast<uint32_t>(views.size());
    }
    View& view(uint32_t key) {
        valid(key && key <= views.size());
        return views[key - 1];
    }
    uint16_t read_unit(uint32_t key) const {
        const auto src = access(key, 1);
        valid(!src.array);
        return input_units()[src.offset];
    }
    // This graph only permits a contiguous sequence of new tail writes.
    // Each individual IL store must be inside its own current array.
    size_t writable(uint32_t key, uint32_t count) {
        const auto dst = access(key, count);
        valid(dst.array && dst.array == current[Chars]);
        const size_t absolute = (dst.array == 1 ? 0u : extent) + dst.offset;
        const size_t at = staged.size();
        const size_t upper = is_appending_builder() ? storage->contents(source_builder).size()
                           : plan.resizing() ? SIZE_MAX : static_cast<size_t>(limit(0));
        valid(absolute == original[Used] + at && at + count <= upper);
        staged.resize(at + count);
        return at;
    }
    void move_text(const Method& caller, const Instruction& ins, uint32_t depth, const Arguments& args) {
        const auto byte_count = args[2];
        valid(!(byte_count % sizeof(char16_t)));
        const auto count = static_cast<uint32_t>(byte_count / sizeof(char16_t));
        const auto src = access(args[1], count);
        const auto output = access(args[0], count);
        if (is_inserting()) {
            valid(output.array >= 1);
            auto& dst_buf = chunk_chars(output.array);
            std::u16string overlap_copy;
            std::u16string_view src_view;
            size_t src_off = src.offset;
            if (!src.array) {
                src_view = input_units();
            } else {
                auto& src_buf = chunk_chars(src.array);
                if (src.array == output.array) {
                    valid(src.offset <= src_buf.size() && count <= src_buf.size() - src.offset);
                    overlap_copy.assign(src_buf.data() + src.offset, count);
                    src_view = overlap_copy;
                    src_off = 0;
                } else {
                    src_view = src_buf;
                }
            }
            valid(src_off <= src_view.size() && count <= src_view.size() - src_off);
            valid(output.offset <= dst_buf.size() && count <= dst_buf.size() - output.offset);
            auto& result = outcome.result;
            plan.move->execute(caller, ins, depth, src_view, src_off * sizeof(char16_t),
                               dst_buf, output.offset * sizeof(char16_t), byte_count, *options, result, trace);
            if (result.status)
                throw ir::Error{result.status, result.method->token, result.il_offset, result.reason, result.image};
            insert_dirty = true;
            return;
        }
        const bool slice = plan.root == InternalSlice;
        if (slice) {
            valid(src.array == 1 && !output.array && !output.offset && !transferred &&
                  src.offset == slice_start && count == slice_length && count == staged.size());
        } else valid(is_reading() ? (src.array && !output.array) : !src.array);
        const auto input = slice ? std::u16string_view(strings->text(receiver)) :
                           is_reading() ? storage->chunk(receiver, src.array) : input_units();
        valid(src.offset <= input.size() && count <= input.size() - src.offset);
        // Preserve destination-relative addresses for the caller. CopyTo
        // stages only the ranges selected by the managed writes.
        const bool external = is_reading() && !is_returning_text();
        std::u16string pending;
        if (external) pending.resize(count);
        const auto dst = external || slice ? 0u : is_reading() ? output.offset : writable(args[0], count);
        auto& result = outcome.result;
        plan.move->execute(caller, ins, depth, input, src.offset * sizeof(char16_t),
                           external ? pending : staged, dst * sizeof(char16_t), byte_count, *options, result, trace);
        if (result.status)
            throw ir::Error{result.status, result.method->token, result.il_offset, result.reason, result.image};
        if (slice) transferred = true;
        if (external && count) outcome.writes.push_back({output.offset, std::move(pending)});
    }

    // Earlier chunks use immutable ordinals + 2. IDs 1 and 2 are reserved
    // for the public receiver and the graph's one private replacement.
    static uint32_t previous(uint32_t ordinal) { return ordinal > 1 ? ordinal + 1 : 0; }
    Fields prior(uint32_t ordinal_id) const {
        valid(ordinal_id > 2 && ordinal_id - 2 < chunks);
        const auto item = storage->chunk_layout(receiver, ordinal_id - 2);
        return {ordinal_id, previous(ordinal_id - 2), item.length, item.offset, item.maximum};
    }
    void copy_prefix(const Method& caller, const Instruction& ins, uint32_t depth, const Arguments& args) {
        valid(rebuilding && !retained && replacement && args[1] == 2 && staged.empty());
        const auto source = prior(args[0]);
        valid(args[2] == source[Used] && args[2] <= replacement);
        retained = args[0] - 2;
        staged.resize(replacement);
        auto& result = outcome.result;
        plan.move->execute(caller, ins, depth, storage->chunk(receiver, retained), 0, staged, 0,
                           args[2] * sizeof(char16_t), *options, result, trace);
        if (result.status)
            throw ir::Error{result.status, result.method->token, result.il_offset, result.reason, result.image};
    }
    void commit_resize() {
        valid(current[Maximum] == original[Maximum] && !vector);
        if (cloned || (!rebuilding && !staged.empty())) {
            auto saved = original;
            if (cloned) saved[Used] = extent;
            valid(!rebuilding && cloned == (replacement != 0) && (!cloned || saved == copy) &&
                  current[Chars] == (cloned ? 2u : 1u) &&
                  current[Previous] == (cloned ? 2u : original[Previous]));
            storage->publish_text(receiver, {current[Offset], current[Used],
                                  cloned ? replacement : extent, current[Maximum]}, staged, cloned);
            return;
        }
        const auto array = current[Chars];
        valid(array && rebuilding == (array == 2) && rebuilding == (retained != 0) &&
              rebuilding == (replacement != 0));
        const auto position = rebuilding ? retained : array == 1 ? chunks : array - 2;
        valid(position && position <= chunks && current[Previous] == previous(position));
        storage->publish_prefix(receiver, position,
            {current[Offset], current[Used], limit(array), current[Maximum]}, staged);
    }

    static Tag local_tag(Role role, uint32_t slot) {
        if (role == ReplaceCharRange) return slot == 2 ? Ref : Num;
        if (role == SpanReplace) return NativeCount;
        if (role == ReplaceValue) return slot == 1 ? Num : NativeCount;
        if (role == InsertPart || role == AppendCore) return Num;
        if (role == InsertRef) return slot == 0 ? Ref : Num;
        if (role == InsertSpanRepeat) return slot == 1 ? Wide : slot == 2 ? Ref : Num;
        if (role == StringAsSpan) return ReadSpan;
        if (role == MakeRoom) return slot == 0 ? Ref : slot == 4 ? ReadSpan : Num;
        if (role == ReplaceChunk) return slot == 0 ? Num : ReadSpan;
        if (role == SetLength) return slot == 1 ? Ref : slot == 3 ? Vec : Num;
        if (role == FindChunk) return Ref;
        if (role == Repeat || role == ExpandRepeat)
            return !slot ? Vec : slot == (role == Repeat ? 2u : 4u) ? WriteSpan : Num;
        if (role == ScalarFill) return slot >= 1 && slot <= 4 ? Nil : NativeCount;
        if (role == ViewGetter) {
            constexpr std::array<Tag, 6> tags = {CharRef, Num, Vec, NativeCount, Num, WriteSpan};
            return tags.at(slot);
        }
        if (role == CursorMove) return Ref;
        if (role == CursorCtor || role == SeriesMove || role == ChunkCount) return Num;
        if (role == ChunkCopy) return !slot ? Ref : slot == 6 ? ReadSpan : Num;
        if (role == ArrayCopy) return WriteSpan;
        if (role == Snapshot) return !slot ? Text : slot == 1 ? Ref : slot == 2 ? Vec : Num;
        if (role == Substring) return slot ? Text : Num;
        if (role == InternalSlice) return NativeCount;
        if (role == MakeString) return NativeHandle;
        if (role == AppendRef) return slot == 0 ? Vec : slot == 1 ? Num : CharRef;
        if (role == ExpandRef) return slot == 3 ? ReadSpan : Num;
        if (role == AsSpan) return WriteSpan;
        if (role == ValueImpl) return NativeHandle;
        return slot ? Vec : Num;
    }
    static Tag constructed(Role role) {
        switch (role) {
        case CursorCtor: return CursorValue;
        case SeriesCtor: return SeriesRef;
        case CharMemoryCtor: case ViewCtor: return MemoryValue;
        case InvalidCtor: case NamedRange: case SimpleRange: return ExceptionObject;
        case Copy: case MakeChunk: return Ref;
        case HandleCtor: return Handle;
        case StackCtor: return StackObject;
        case ReadCtor: case ReadArray: return ReadSpan;
        case SpanCtor: case ArrayCtor: case RepeatCtor: return WriteSpan;
        case NativeCtor: return NativeHandle;
        default: throw StorageError{3, "unknown builder construction"};
        }
    }
