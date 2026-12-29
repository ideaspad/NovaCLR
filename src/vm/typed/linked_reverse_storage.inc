    // The receiver is a store-local ID. An element access reacquires the
    // owning array, so neither a managed byref nor a host pointer spans a call.
    uint32_t array_extent() const {
        if (vector_i32) return static_cast<uint32_t>(vector_i32->size());
        if (raw_ints) return static_cast<uint32_t>(raw_ints->size());
        if (!receiver) return 0;
        if (plan.element != E::I4 && !stores) throw StorageError{3, "missing reverse array stores"};
        switch (plan.lane) {
        case E::U1: return stores->bytes.size(receiver);
        case E::Char: return stores->chars.size(receiver);
        case E::I8:
            // ArrayViews indexes private wide vectors with std::vector::at.
            try {
                return stores->wide.long_length(receiver);
            } catch (const std::out_of_range&) {
                throw StorageError{3, "invalid wide array"};
            }
        case E::String: return static_cast<uint32_t>(stores->strings.array_length(receiver));
        case E::I4:
            if (arrays->is_array(receiver)) return static_cast<uint32_t>(arrays->length(receiver));
            break;
        default: break;
        }
        throw StorageError{3, "invalid reverse array projection"};
    }

    uint64_t load(uint32_t index) const {
        if (vector_i32) return static_cast<uint32_t>(vector_i32->at(index));
        if (raw_ints) return static_cast<uint32_t>((*raw_ints)[index]);
        if (!array) {
            const auto& words = lists->items(receiver, static_cast<uint8_t>(plan.element));
            if (plan.element != E::R8) return static_cast<uint32_t>(words[index]);
            uint64_t value = 0;
            std::memcpy(&value, words.data() + index * 2u, sizeof(value));
            return value;
        }
        switch (plan.lane) {
        case E::U1: return stores->bytes.read(receiver, index);
        case E::Char: return stores->chars.read(receiver, index);
        case E::I4: return static_cast<uint32_t>(arrays->element(receiver, static_cast<int32_t>(index)));
        case E::I8: return stores->wide.read_long(receiver, index);
        case E::String: return stores->strings.element(receiver, static_cast<int32_t>(index));
        default: throw StorageError{3, "invalid reverse load"};
        }
    }

    void store(uint32_t index, uint64_t value) const {
        const auto low = static_cast<uint32_t>(value);
        if (!array) {
            lists->add_storage(receiver).data[index] = interp::signed_bits(low);
            return;
        }
        switch (plan.lane) {
        case E::U1: stores->bytes.write(receiver, index, static_cast<uint8_t>(low)); break;
        case E::Char: stores->chars.write(receiver, index, static_cast<uint16_t>(low)); break;
        case E::I4: arrays->set_element(receiver, static_cast<int32_t>(index), interp::signed_bits(low)); break;
        case E::I8: stores->wide.write_long(receiver, index, value); break;
        case E::String: stores->strings.set_element(receiver, static_cast<int32_t>(index), low); break;
        default: throw StorageError{3, "invalid reverse store"};
        }
    }

    // One Unsafe.ReadUnaligned or WriteUnaligned operation on a byte array.
    // The VM assembles the requested little-endian word. All byte ordering,
    // position changes and repetition remain in the decoded CoreLib methods.
    Word transfer(Part part, const Arguments& args, const Method& caller, const Instruction& site) {
        const bool write = part == Write4 || part == Write8;
        const auto width = part == Read8 || part == Write8 ? 8u : 4u;
        const auto at = args[0].value;
        uint64_t value = 0;
        if (!binder) {
            if (!array || plan.lane != E::U1 || at > extent || width > extent - at) {
                fail(3, caller, site.il, "invalid unaligned reverse transfer");
                return {};
            }
            for (uint32_t i = 0; i < width; ++i) {
                const auto index = static_cast<uint32_t>(at) + i;
                if (write) stores->bytes.write(receiver, index, static_cast<uint8_t>(args[1].value >> (8 * i)));
                else value |= uint64_t{stores->bytes.read(receiver, index)} << (8 * i);
            }
        }
        return write ? Word{} : Word{width == 8 ? K::Wide : K::Integer, value};
    }

    K local_kind(Part id, uint32_t index) const {
        if (id == Scalar) return K::Native;
        if (id == ReverseInner) return index < 2 ? K::Byref : K::Element;
        if (id != ReverseLane) return K::Integer;
        if (index < 2) return K::Native;
        require(plan.lane == E::U1 && index >= 9 && index <= 14, "unexpected reverse vector local");
        if (index == 9 || index == 12) return K::Native;
        return index < 12 ? K::Wide : K::Integer;
    }
