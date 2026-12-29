    // Each invocation stages the fields of a single enumerator, its
    // ReadOnlyMemory result and any exception under construction. The
    // series index is committed only after a successful managed return.
    Cursor* cursor = nullptr;
    std::array<uint32_t, ErrorResult - CursorFirst + 1> cursor_fields{};
    uint32_t initialized = 0;

    uint32_t& part(Field field) { return cursor_fields.at(field - CursorFirst); }

    static Tag cursor_owner(Field field) {
        if (field <= CursorSeries) return CursorAddress;
        if (field <= Position) return SeriesRef;
        if (field <= MemoryLength) return MemoryAddress;
        return ExceptionObject;
    }

    static Tag cursor_tag(Field field) {
        switch (field) {
        case CursorFirst: case CursorItem: return Ref;
        case CursorSeries: return SeriesRef;
        case Items: return SeriesArray;
        case MemoryItems: return Vec;
        case ErrorText: return Text;
        default: return Num;
        }
    }

    std::vector<uint32_t>& series() {
        valid(cursor && cursor->series);
        return cursor->series->chunks;
    }

    // ChunkCount and both traversal orders come from the source IL.
    // Ordinals, including the null ordinal zero, never name another owner.
    void enumerate() {
        valid(cursor != nullptr);
        chunks = receiver ? storage->chunk_count(receiver) : 0;
        const bool create = plan.root == CursorCreate;
        if (create) {
            valid(series().empty());
        } else {
            valid(cursor->first <= chunks && cursor->current <= chunks);
            part(CursorFirst) = cursor->first;
            part(CursorItem) = cursor->current;
            if (cursor->series) {
                valid(cursor->series->owner == receiver && !series().empty() && series().size() <= chunks);
                part(CursorSeries) = 1;
                part(Items) = 1;
                part(Position) = cursor->series->position;
            }
        }
        const auto result = run(plan.root, {create ? chunks : 1u}, 1);
        if (create) {
            valid(result == 1 && part(CursorFirst) == chunks && !part(CursorItem) &&
                  (part(CursorSeries) != 0) == !series().empty() && initialized == series().size());
            cursor->first = part(CursorFirst);
            cursor->series->owner = receiver;
            cursor->series->position = part(Position);
        } else if (plan.root == CursorCopy) {
            valid(result == 1);
        } else if (plan.root == CursorMove) {
            valid(result <= 1 && part(CursorItem) <= chunks && (!result || part(CursorItem)));
            cursor->current = part(CursorItem);
            cursor->moved = result != 0;
            if (cursor->series) cursor->series->position = part(Position);
        } else {
            valid(plan.root == CursorCurrent && result == 1 && part(MemoryItems) == cursor->current);
            // A view can only expose initialized characters, even when the
            // actual backing array's capacity exceeds the occupied prefix.
            const auto length = storage->chunk(receiver, part(MemoryItems)).size();
            valid(part(MemoryIndex) <= length && part(MemoryLength) <= length - part(MemoryIndex));
            cursor->array = part(MemoryItems);
            cursor->start = part(MemoryIndex);
            cursor->length = part(MemoryLength);
        }
    }
