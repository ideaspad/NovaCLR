    std::map<uint32_t, ValueLayout> measured_layouts_;

    Value managed_layout_call(const Call& call, const std::vector<Value>& args, Location site) {
        const auto selector = call.id & 0xff000000u;
        const auto row = call.id & 0xffffffu;
        const bool offset = selector == checked_reference::field_offset;
        if (selector == checked_reference::unbox_struct) {
            const auto target = call.owner.token;
            const auto arg = args.at(0);
            site.nonnull(arg);
            if (arg.kind != Kind::BoxedStruct || values_.type(arg.bits) != target)
                site.error(6, "System.InvalidCastException");
            return {arg.bits, Kind::StructAddress};
        }
        if (selector == checked_reference::managed_size || selector == checked_reference::has_references) {
            const auto target = call.owner.kind == Kind::Struct && call.owner.token ? call.owner.token
                                                                                    : (0x02000000u | row);
            const auto& layout = values_.layout_of(target);
            if (selector == checked_reference::has_references)
                return Value::number(!layout.descriptor().reference_offsets.empty());
            return Value::number(static_cast<int32_t>(layout.descriptor().size_bytes));
        }
        uint32_t token = 0x02000000u | row;
        if (!row) {
            const auto arg = args.at(0);
            if (!arg.bits) site.error(6, "System.ArgumentNullException");
            if (selector == checked_reference::object_size) {
                if (arg.kind == Kind::BoxedStruct) token = values_.type(arg.bits);
                else if (arg.kind == Kind::Object && !boxed_enums_.count(arg.bits)) {
                    if (storage_.boxed(arg.bits, Kind::I8) || storage_.boxed(arg.bits, Kind::U8) ||
                        storage_.boxed(arg.bits, Kind::Character)) return Value::number(1);
                    if (storage_.boxed(arg.bits, Kind::I16) || storage_.boxed(arg.bits, Kind::U16))
                        return Value::number(2);
                    if (storage_.boxed(arg.bits, Kind::I32) || storage_.boxed(arg.bits, Kind::F32) ||
                        storage_.boxed(arg.bits, Kind::U32) || storage_.boxed(arg.bits, Kind::Boolean))
                        return Value::number(4);
                    if (storage_.boxed(arg.bits, Kind::I64) || storage_.boxed(arg.bits, Kind::U64) ||
                        storage_.boxed(arg.bits, Kind::F64)) return Value::number(8);
                    site.error(5, "unsupported boxed layout");
                } else site.error(5, "unsupported object layout");
            } else {
                token = arg.bits;
                if (!offset && (token == static_cast<uint32_t>(Kind::I32) ||
                    token == static_cast<uint32_t>(Kind::Boolean))) return Value::number(4);
            }
        }
        if ((token >> 24) != 2) site.error(5, "expected local value type");
        auto it = measured_layouts_.find(token);
        if (it == measured_layouts_.end()) {
            if (measured_layouts_.size() >= 128) site.error(7, "layout query budget");
            try {
                it = measured_layouts_.emplace(token, ValueLayout::load(*plan_.image, token)).first;
            } catch (const metadata::ParseError& error) {
                site.error(error.status, error.reason);
            }
        }
        const auto& layout = it->second;
        const auto size = layout.descriptor().size_bytes;
        // Only shapes whose complete native and managed representations agree
        // are accepted. In particular, Boolean and Char require marshaling.
        if (!layout.numeric_storage() || !layout.descriptor().reference_offsets.empty())
            site.error(5, "unsupported unmanaged layout");
        if (!dynamic_module_) dynamic_module_ = std::make_unique<Module>(*plan_.image);
        const auto& tables = dynamic_module_->tables;
        const auto type = token & 0xffffffu;
        const auto first = tables.get(2, type, 4);
        const auto last = type == tables.count(2) ? tables.count(4) + 1 : tables.get(2, type + 1, 4);
        if (last < first || last - first > remaining_) site.error(7, "layout field budget");
        remaining_ -= last - first;
        std::string name;
        if (offset) {
            if (!args.back().bits) site.error(6, "System.ArgumentNullException");
            const auto bytes = interval_utf8(strings_.text(args.back().bits));
            name.assign(bytes.begin(), bytes.end());
        }
        const ValueMember* match = nullptr;
        for (uint32_t i = first; i < last; ++i) {
            const auto flags = tables.get(4, i, 0);
            if (flags & 0x10) continue;
            const auto signature = tables.blob(tables.get(4, i, 2));
            if ((flags & 0x1000u) || signature.size != 2) site.error(5, "non-scalar marshaling");
            const auto tag = plan_.image->bytes.at(signature.offset + 1);
            if (tag == 2 || tag == 3 || !checked_reference::width(tag))
                site.error(5, "non-blittable field");
            if (offset && tables.string(tables.get(4, i, 1)) == name) {
                if (match) site.error(5, "ambiguous field name");
                match = layout.member(0x04000000u | i);
            }
        }
        if (!offset) return Value::number(static_cast<int32_t>(size));
        if (!match) site.error(6, "System.ArgumentException");
        return Value::from({call.signature.result.kind, match->offset});
    }

    // A managed interior address always retains its checked owner. Comparisons
    // do not expose the relative placement of unrelated objects or frames.
    Value managed_reference_call(const Call& call, const std::vector<Value>& args, Location site) {
        using Op = checked_reference::Op;
        const auto op = checked_reference::operation(call.id);
        const auto tag = (call.id >> 8) & 255u;
        const auto width = checked_reference::width(tag);
        const auto result = call.signature.result.kind;
        const auto converted = [&](uint32_t type, uint64_t bits) {
            switch (type) {
            case 2: case 5: bits &= 255; break;
            case 4: bits = ((bits & 255) ^ 128u) - 128u; break;
            case 3: case 7: bits &= 65535; break;
            case 6: bits = ((bits & 65535) ^ 32768u) - 32768u; break;
            default: break;
            }
            if (checked_reference::width(type) < 8) bits = static_cast<uint32_t>(bits);
            return Value::from({result, bits});
        };
        if (op == Op::Size) return Value::number(static_cast<int32_t>(width ? width : sizeof(void*)));
        if (op == Op::Null) return {0, result};
        const auto a = args.at(0);
        if (op == Op::ReadCarrier || op == Op::WriteCarrier) {
            const auto size = buffer_length(a, site);
            const auto start = args.at(1).bits;
            if (start > size || width > size - start) site.error(5, "managed carrier range exceeded");
            if (op == Op::ReadCarrier) {
                uint64_t bits = 0;
                for (uint32_t i = 0; i < width; ++i)
                    bits |= uint64_t{buffer_byte(a, start + i, false)} << (8 * i);
                return converted(tag, bits);
            }
            const auto bits = args.at(2).numeric().bits;
            for (uint32_t i = 0; i < width; ++i)
                buffer_byte(a, start + i, true, static_cast<uint8_t>(bits >> (8 * i)));
            return {};
        }
        if (op == Op::ReadBox) {
            if (!args.at(1).bits) site.error(6, "System.ArgumentNullException");
            if (!a.numeric().bits) return {0, Kind::Object};
            if (args[1].bits != static_cast<uint32_t>(Kind::I32)) site.error(5, "unsupported structure box");
            const auto bits = heap_.type_memory.access(a.numeric().bits, 0, 4, false, 0);
            return {storage_.box(interp::signed_bits(static_cast<uint32_t>(bits))), Kind::Object};
        }
        if (op == Op::WriteBox) {
            const auto address = args.at(1).numeric().bits;
            if (!a.bits || !address) site.error(6, "System.ArgumentNullException");
            if (a.kind != Kind::Object || boxed_enums_.count(a.bits)) site.error(5, "unsupported structure box");
            for (const auto kind : {Kind::I8, Kind::U8, Kind::I16, Kind::U16, Kind::I32, Kind::U32}) {
                if (!storage_.boxed(a.bits, kind)) continue;
                const auto size = kind == Kind::I8 || kind == Kind::U8 ? 1u :
                    kind == Kind::I16 || kind == Kind::U16 ? 2u : 4u;
                const auto bits = static_cast<uint32_t>(storage_.unbox(a.bits, kind));
                heap_.type_memory.access(address, 0, size, true, bits);
                return {};
            }
            for (const auto kind : {Kind::I64, Kind::U64, Kind::F32, Kind::F64}) {
                if (!storage_.boxed(a.bits, kind)) continue;
                const auto bits = storage_.unbox_i64(a.bits, kind);
                heap_.type_memory.access(address, 0, kind == Kind::F32 ? 4 : 8, true, bits);
                return {};
            }
            site.error(5, "unsupported structure box");
        }
        if (op == Op::ObjectAs) {
            if (!a.bits) return {0, result};
            if (result == Kind::String && a.kind != Kind::String)
                site.error(5, "unchecked reference reinterpretation");
            return a;
        }
        if (op == Op::Cast) {
            const auto target = call.id & 255u;
            if (width != checked_reference::width(target)) site.error(6, "System.NotSupportedException");
            return converted(target, a.numeric().bits);
        }
        if (op == Op::Unbox) {
            site.nonnull(a);
            if (a.kind != Kind::Object || boxed_enums_.count(a.bits) || !storage_.boxed(a.bits))
                site.error(6, "System.InvalidCastException");
            return {a.bits, Kind::ByRef, boxed_payload};
        }
        if (op == Op::AsRef || op == Op::As) return a;
        const auto is_null = [](Value v) {
            return !v.bits && !v.index && !v.frame && !v.field && !v.stack_backed;
        };
        if (op == Op::IsNull) return Value::number(is_null(a));
        const auto checked_bytes = [&](Value v, uint32_t n, bool write) {
            if (v.kind != Kind::ByteAddress || v.stack_backed || v.frame || v.field || (write && v.read_only))
                site.error(5, "unsupported managed byte reference");
            if (!n) return;
            if (!v.bits) site.error(6, "System.NullReferenceException");
            const auto size = bytes_.size(v.bits);
            if (v.index > size || n > size - v.index) site.error(5, "managed byte range exceeded");
        };
        if (op == Op::Write || op == Op::Read) {
            checked_bytes(a, width, op == Op::Write);
            if (op == Op::Read) {
                uint64_t value = 0;
                for (uint32_t i = 0; i < width; ++i)
                    value |= uint64_t{bytes_.read(a.bits, a.index + i)} << (8 * i);
                return converted(tag, value);
            }
            const auto value = args.at(1).numeric().bits;
            for (uint32_t i = 0; i < width; ++i)
                bytes_.write(a.bits, a.index + i, static_cast<uint8_t>(value >> (8 * i)));
            return {};
        }
        const auto b = args.at(1);
        if (op == Op::CopyBlock || op == Op::FillBlock) {
            const auto n = args.at(2).bits;
            checked_bytes(a, n, true);
            if (op == Op::CopyBlock) {
                checked_bytes(b, n, false);
                if (a.bits == b.bits && a.index != b.index && n > (a.index > b.index ?
                    a.index - b.index : b.index - a.index)) site.error(5, "overlapping managed byte ranges");
            }
            if (n > remaining_) site.error(7, "managed block budget");
            remaining_ -= n;
            for (uint32_t i = 0; i < n; ++i) {
                const auto value = op == Op::CopyBlock ? bytes_.read(b.bits, b.index + i) : static_cast<uint8_t>(b.bits);
                bytes_.write(a.bits, a.index + i, value);
            }
            return {};
        }
        const auto array_length = [&](Value v) {
            if (v.stack_backed || v.field || v.frame || !v.bits || v.index == boxed_payload)
                site.error(5, "managed arithmetic requires an array");
            if (v.kind == Kind::ByteAddress) return bytes_.size(v.bits);
            if (v.kind != Kind::ByRef || !storage_.is_array(v.bits)) site.error(5, "expected managed integer array");
            return static_cast<uint32_t>(storage_.length(v.bits));
        };
        if (op == Op::Add || op == Op::Subtract || op == Op::AddBytes || op == Op::SubtractBytes) {
            const auto raw = b.numeric().bits;
            if (!raw) return a;
            const bool wide = b.kind == Kind::I64;
            const bool negative = (call.id & 255u) != 0x19 && (wide ? raw >> 63 : raw >> 31);
            auto magnitude = negative ? (wide ? uint64_t{0} - raw : uint32_t{0} - b.bits) : raw;
            if (op == Op::AddBytes || op == Op::SubtractBytes) {
                if (!width || magnitude % width) site.error(5, "misaligned managed byte offset");
                magnitude /= width;
            }
            const auto length = array_length(a);
            const bool backwards = negative != (op == Op::Subtract || op == Op::SubtractBytes);
            if (a.index > length || magnitude > (backwards ? a.index : length - a.index))
                site.error(5, "managed reference outside array");
            auto out = a;
            if (backwards) out.index -= static_cast<uint32_t>(magnitude);
            else out.index += static_cast<uint32_t>(magnitude);
            return out;
        }
        const bool shared = a.kind == b.kind && a.frame == b.frame && a.bits == b.bits &&
                            a.field == b.field && a.stack_backed == b.stack_backed;
        if (op == Op::Same) return Value::number(shared && a.index == b.index);
        if (!shared) site.error(5, "managed ordering requires one owner");
        if (a.index != b.index) {
            const auto length = array_length(a);
            if (a.index > length || b.index > length || b.index == boxed_payload)
                site.error(5, "managed comparison outside array");
        }
        switch (op) {
        case Op::Distance: {
            const auto delta = (static_cast<int64_t>(b.index) - a.index) * width;
            return Value::from({result, static_cast<uint64_t>(delta)});
        }
        case Op::Greater: return Value::number(a.index > b.index);
        case Op::GreaterEqual: return Value::number(a.index >= b.index);
        case Op::Less: return Value::number(a.index < b.index);
        case Op::LessEqual: return Value::number(a.index <= b.index);
        default: site.error(3, "invalid managed reference operation");
        }
    }
