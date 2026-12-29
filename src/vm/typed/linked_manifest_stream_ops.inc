        } else if (op == 0x50) {
            push({K::Assembly, stack.pop(K::AssemblyRef).id});
        } else if (op == 0x54) {
            const auto value = stack.pop(K::Int);
            stack.pop(K::OutSize);
            require(id == Id::GetResource && !stack.initialized && !value.id, "invalid resource size reset");
            stack.initialized = 1;
        } else if (op == 0x6e || op == 0x6a) {
            require(stack.size, "missing resource width conversion");
            if (stack.cells[stack.size - 1].kind == K::Data) {
                auto value = stack.pop(K::Data);
                value.kind = K::DataEnd;
                push(value);
            } else {
                const auto value = stack.pop(K::Int).id;
                require(op == 0x6e || !value, "unsupported signed manifest length");
                push({K::Wide, value});
            }
        } else if (op == 0x58 && id == Id::Initialize) {
            const auto count = stack.pop(K::Wide).id;
            auto pointer = stack.pop(K::DataEnd);
            require(check || count <= pointer.count, "invalid resource extent");
            pointer.offset = count;
            push(pointer);
        } else if (op == 0xfe04) {
            const auto rhs = stack.pop(K::Wide).id;
            const auto lhs = stack.pop(K::Wide).id;
            // Both operands are zero-extended UInt32 values in Int64 slots.
            push({K::Int, static_cast<uint32_t>(lhs < rhs)});
        } else if (op == 0xe0 && id == Id::GetResource) {
            require(stack.size, "missing pin conversion");
            const auto kind = stack.cells[stack.size - 1].kind;
            const auto value = stack.pop(kind);
            if (kind == K::OutSize || kind == K::PinnedText) {
                push({kind == K::OutSize ? K::SizePointer : K::NamePointer, value.id});
            } else {
                require(kind == K::Int && !value.id && stack.initialized == 3 && pc + 1 < fn.code.size(),
                        "invalid resource unpin");
                const auto store = fn.code[pc + 1].op;
                require(store == 0x0b || store == 0x0d, "invalid released resource pin");
                push({store == 0x0b ? K::OutSize : K::PinnedText});
            }
        } else if ((op == 0xe0 || op == 0xd3) && id == Id::Initialize) {
            require(stack.size, "missing resource pointer");
            const auto kind = stack.cells[stack.size - 1].kind;
            const auto value = stack.pop(kind);
            if (kind == K::DataEnd) push(value);
            else {
                require(kind == K::Wide || (kind == K::Int && !value.id), "invalid stream size");
                push({K::Native, value.id});
            }
        } else if (op == 0xe0 && (id == Id::Open || id == Id::NullPointer)) {
            require(!stack.pop(K::Int).id, "non-null literal pointer");
            push({K::Data});
        } else if (op == 0xd3 && id == Id::MarshalName) {
            require(!stack.pop(K::Int).id, "non-null literal text pin");
            push({K::PinnedText});
        } else if (op == 0x7d && id == Id::AssemblyCtor) {
            const bool pointer = step.field == Field::QPointer;
            const auto value = stack.pop(pointer ? K::Pointer : K::Native);
            stack.pop(K::Self);
            require(stack.initialized == (pointer ? 0u : 1u), "invalid assembly wrapper");
            if (pointer) self.id = value.id;
            else self.count = value.id;
            stack.initialized |= pointer ? 1u : 2u;
        } else if (op == 0x7d && id == Id::Initialize) {
            const auto field = step.field;
            const auto slot = 1u << (static_cast<unsigned>(field) - static_cast<unsigned>(Field::Data));
            const auto value = stack.pop(field == Field::Data ? K::Data :
                                         field >= Field::Access ? K::Int : K::Native);
            stack.pop(K::StreamSelf);
            require(!(stack.initialized & slot), "duplicate resource stream initialization");
            if (!check) {
                const auto& region = context->region;
                if (field == Field::Data)
                    require(value.id == region.assembly && value.count == region.size, "wrong resource data");
                else if (field == Field::Size || field == Field::Capacity)
                    require(value.id == region.size, "wrong resource length");
                else
                    require(value.id == (field == Field::Offset ? 0u : 1u), "invalid resource mode");
                context->fields |= slot;
            }
            stack.initialized |= slot;
        } else if (op == 0x7d && id == Id::StreamCtor) {
            const auto owner = stack.pop(K::Assembly);
            stack.pop(K::StreamSelf);
            require(!stack.initialized && (check || (context->fields == 63 && owner.id == context->requester)),
                    "invalid resource stream owner");
            self.id = owner.id;
            stack.initialized = 3;
