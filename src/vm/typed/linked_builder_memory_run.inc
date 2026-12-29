    Bounds* bounds = nullptr;
    // Both backing kinds are already live in the interpreter. Neither the
    // projected type handle nor the local byref number leaves this graph.
    uint32_t view_class() const {
        valid(bounds && bounds->present);
        return bounds->text ? plan.string_type : output_array;
    }

    uint32_t view_service(Role role, const Arguments& args) {
        switch (role) {
        case NullReference: return borrow(0);
        case AsCharacter: return args[0];
        case AsText:
            valid(bounds->text && args[0] == output_array);
            return bounds->text;
        case AsArray:
            valid(!bounds->text && bounds->present && args[0] == output_array);
            return args[0];
        case ArrayTable:
            valid(args[0] == output_array);
            return view_class();
        case AsAddress:
            valid(args[0] == view_class());
            return args[0];
        case AddUnsigned: return advance(args[0], args[1]);
        default: throw StorageError{5, "invalid character memory dependency"};
        }
    }

    void project(uint32_t start, uint32_t length) {
        valid(bounds && bounds->start <= bounds->extent && bounds->count <= bounds->extent - bounds->start);
        valid(bounds->present || (!bounds->extent && !bounds->text));
        source_text = bounds->text;
        const auto object = bounds->present ? output_array : 0u;
        part(MemoryItems) = object;
        part(MemoryIndex) = bounds->start;
        part(MemoryLength) = bounds->count;
        const auto result = run(plan.root, {1, start, length}, 1);
        if (plan.root == ViewLength) {
            valid(result == bounds->count);
            return;
        }
        uint32_t offset, count;
        if (plan.root == ViewTail || plan.root == ViewSlice) {
            valid(result == 1 && part(MemoryItems) == object);
            offset = part(MemoryIndex);
            count = part(MemoryLength);
        } else {
            const auto& output = view(result);
            const auto ref = access(output.reference, output.length);
            valid(!ref.array);
            offset = ref.offset;
            count = output.length;
        }
        // Bounds are relative to the consumed window, never the entire
        // backing. In particular, unused builder capacity cannot escape.
        valid(offset >= bounds->start && offset - bounds->start <= bounds->count &&
              count <= bounds->count - (offset - bounds->start));
        bounds->start = offset;
        bounds->count = count;
    }
