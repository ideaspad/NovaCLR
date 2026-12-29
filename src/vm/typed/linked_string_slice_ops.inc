        } else if (op == 0x4a && id == Id::CompareInt) {
            push({K::Int, stack.pop(K::IntRef).id});
        } else if (op == 0xfe04 && id == Id::SignInt) {
            const auto rhs = static_cast<int32_t>(stack.pop(K::Int).id);
            const auto lhs = static_cast<int32_t>(stack.pop(K::Int).id);
            push({K::Int, static_cast<uint32_t>(lhs < rhs)});
        } else if (op == 0x8c && (id == Id::ThrowNegativeInt || id == Id::ThrowGreaterInt)) {
            push({K::BoxInt, stack.pop(K::Int).id});
        } else if ((op == 0x6e || op == 0x6a) && (id == Id::SubstringRange || id == Id::Remove)) {
            const auto low = stack.pop(K::Int).id;
            const auto high = op == 0x6a && low > INT32_MAX ? UINT32_MAX : 0u;
            push({K::WideSize, low, high});
        } else if (op == 0x58 && id == Id::SubstringRange) {
            // conv.u8 followed by add must preserve the carry in the
            // start + length check even when both arguments are negative.
            const auto rhs = stack.pop(K::WideSize);
            const auto lhs = stack.pop(K::WideSize);
            const auto low = lhs.id + rhs.id;
            push({K::WideSize, low, lhs.count + rhs.count + (low < lhs.id ? 1u : 0u)});
        } else if (op == 0x58 && id == Id::SpanFill) {
            const auto rhs = stack.pop(K::Native).id;
            const auto lhs = stack.pop(K::Native).id;
            require(check || rhs <= UINT32_MAX - lhs, "manifest fill offset overflow");
            push({K::Native, lhs + rhs});
        } else if (op == 0x66 && id == Id::SpanFill) {
            push({K::Native, ~stack.pop(K::Native).id});
        } else if (op == 0x5f && id == Id::SpanFill) {
            const auto rhs = stack.pop(K::Native).id;
            push({K::Native, stack.pop(K::Native).id & rhs});
        } else if (op == 0x81 && id == Id::SpanFill) {
            const auto unit = stack.pop(K::Int).id;
            const auto addr = stack.pop(K::CharRef);
            if (!check) {
                require(addr.pending && addr.count >= 1, "invalid fill destination");
                auto* dst = context->pending.region(addr.offset, 1);
                const auto ch = static_cast<char16_t>(unit & 0xffffu);
                std::memcpy(dst, &ch, sizeof(char16_t));
            }
        } else if (op == 0x30 && (id == Id::PadLeftChar || id == Id::PadRightChar)) {
            const auto rhs = static_cast<int32_t>(stack.pop(K::Int).id);
            const auto lhs = static_cast<int32_t>(stack.pop(K::Int).id);
            merge(ins.target);
            if (!check && lhs > rhs) {
                next = ins.target;
                fallthrough = false;
            }
        } else if ((op == 0x39 || op == 0x3a) && id == Id::SpanFill) {
            const auto value = stack.pop(K::Int).id;
            const bool taken = op == 0x3a ? value != 0 : value == 0;
            merge(ins.target);
            if (check && op == 0x39 && pc == 3) {
                fallthrough = false;
            } else if (!check) {
                if (op == 0x39 && pc == 3) require(taken, "unexpected SIMD fill path");
                if (taken) {
                    next = ins.target;
                    fallthrough = false;
                }
            }
        } else if (op == 0x44 && id == Id::SpanFill) {
            const auto rhs = stack.pop(K::Native).id;
            const auto lhs = stack.pop(K::Native).id;
            merge(ins.target);
            if (!check && lhs < rhs) {
                next = ins.target;
                fallthrough = false;
            }
        } else if (op == 0x2c && id == Id::SpanFill) {
            const auto value = stack.pop(K::Native).id;
            merge(ins.target);
            if (!check && !value) {
                next = ins.target;
                fallthrough = false;
            }
        } else if ((op == 0x36 && id == Id::SubstringRange) || (op == 0x31 && id == Id::Remove) ||
                   (op == 0x33 && id == Id::SubstringRange)) {
            bool taken;
            if (op == 0x33) {
                const auto rhs = stack.pop(K::Int).id;
                taken = stack.pop(K::Int).id != rhs;
            } else {
                const auto rhs = stack.pop(K::WideSize);
                const auto lhs = stack.pop(K::WideSize);
                const uint32_t bias = op == 0x31 ? 0x80000000u : 0u;
                taken = lhs.count == rhs.count ? lhs.id <= rhs.id : (lhs.count ^ bias) < (rhs.count ^ bias);
            }
            merge(ins.target);
            if (!check && taken) {
                next = ins.target;
                fallthrough = false;
            }
