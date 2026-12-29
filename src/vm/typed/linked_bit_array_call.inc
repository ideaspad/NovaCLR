    std::map<uint32_t, uint32_t> bit_array_bytes_;
    uint32_t empty_bit_array_bytes_ = 0;

    void sync_bit_array_state(uint32_t id) {
        const auto it = bit_states_.find(id);
        if (it == bit_states_.end() || it->second.kind != Kind::PackedBits) return;
        auto& state = it->second;
        const auto bit_it = bit_array_bytes_.find(id);
        const uint32_t arr_id = bit_it == bit_array_bytes_.end() ? 0u : bit_it->second;
        const uint32_t words = (state.length + 31u) / 32u;
        state.words.assign(words, 0u);
        if (!arr_id || !words) return;
        const uint32_t byte_len = bytes_.size(arr_id);
        for (uint32_t w = 0; w < words; ++w) {
            uint32_t word = 0;
            for (uint32_t b = 0; b < 4u; ++b) {
                const uint32_t idx = w * 4u + b;
                if (idx < byte_len) word |= static_cast<uint32_t>(bytes_.read(arr_id, idx)) << (b * 8u);
            }
            state.words[w] = word;
        }
    }

    void bit_array_call(Frame& frame, const Instruction& ins, const Call& bound, Location site,
                        const LinkedBitArray& graph) {
        const auto& target = graph.target();
        const auto arity = bound.signature.parameters.size();
        const bool construct = ins.op == 0x73;
        const auto size = frame.stack.size();
        const size_t needed = arity + (construct ? 0u : 1u);
        if ((ins.op != 0x28 && ins.op != 0x6f && ins.op != 0x73) || ins.constraint || ins.tail ||
            bound.method != ins.operand || !bound.signature.instance ||
            bound.owner != Type{Kind::PackedBits} || arity != target.parameter_count ||
            construct != graph.constructs() || size < needed)
            site.error(3, "invalid BitArray dispatch");
        const auto first = size - needed;
        uint32_t receiver_id = 0;
        if (!construct) {
            const auto receiver = frame.stack[first];
            if (ins.op == 0x6f) site.nonnull(receiver);
            if (!receiver.bits) site.error(6, "System.NullReferenceException");
            if (receiver.kind != Kind::Object || !bit_states_.count(receiver.bits) ||
                bit_states_.at(receiver.bits).kind != Kind::PackedBits)
                site.error(3, "invalid BitArray receiver");
            receiver_id = receiver.bits;
        }
        if (frames_.size() >= depth_ || !remaining_) site.error(7, "BitArray depth or fuel limit");
        const auto available = depth_ - static_cast<uint32_t>(frames_.size());

        std::vector<LinkedBitArray::CallArg> call_args(arity);
        for (size_t i = 0; i < arity; ++i) {
            const auto val = frame.stack[first + (construct ? 0u : 1u) + i];
            const auto param = bound.signature.parameters[i];
            if (param.kind == Kind::PackedBits) {
                if (val.bits && (val.kind != Kind::Object || !bit_states_.count(val.bits) ||
                                 bit_states_.at(val.bits).kind != Kind::PackedBits))
                    site.error(3, "invalid BitArray argument");
                call_args[i] = {val.bits, LinkedBitArray::ArrayKind::Null, true};
            } else if (param.kind == Kind::ByteArray || param.kind == Kind::Array ||
                       param.kind == Kind::BooleanArray || param.kind == Kind::SystemArray) {
                auto ak = LinkedBitArray::ArrayKind::Null;
                if (val.bits) {
                    if (val.kind == Kind::ByteArray) ak = LinkedBitArray::ArrayKind::Byte;
                    else if (val.kind == Kind::Array) ak = LinkedBitArray::ArrayKind::Int;
                    else if (val.kind == Kind::BooleanArray) ak = LinkedBitArray::ArrayKind::Bool;
                    else if (val.kind == Kind::ObjectArray) ak = LinkedBitArray::ArrayKind::Object;
                    else if (val.kind == Kind::SystemArray) ak = LinkedBitArray::ArrayKind::Matrix;
                    else site.error(3, "invalid BitArray array argument");
                }
                call_args[i] = {val.bits, ak, false};
            } else {
                call_args[i] = {val.bits, LinkedBitArray::ArrayKind::Null, false};
            }
        }

        std::vector<uint32_t> created_ids;
        const auto alloc_bit_array = [&]() -> uint32_t {
            if (bit_states_.size() >= 4096) site.error(7, "collection count budget exhausted");
            const auto id = storage_.object(0);
            BitCollectionState data{};
            data.kind = Kind::PackedBits;
            data.root = id;
            bit_states_.emplace(id, std::move(data));
            bit_array_bytes_[id] = 0u;
            created_ids.push_back(id);
            return id;
        };
        if (construct) {
            receiver_id = alloc_bit_array();
        }

        LinkedBitArray::Host host{};
        host.alloc_bit_array = alloc_bit_array;
        host.get_array = [&](uint32_t id) -> uint32_t {
            const auto it = bit_array_bytes_.find(id);
            return it == bit_array_bytes_.end() ? 0u : it->second;
        };
        host.set_array = [&](uint32_t id, uint32_t arr) {
            bit_array_bytes_[id] = arr;
        };
        host.get_length = [&](uint32_t id) -> int32_t {
            return static_cast<int32_t>(bit_states_.at(id).length);
        };
        host.set_length = [&](uint32_t id, int32_t len) {
            bit_states_.at(id).length = static_cast<uint32_t>(len);
        };
        host.get_version = [&](uint32_t id) -> int32_t {
            return static_cast<int32_t>(bit_states_.at(id).version);
        };
        host.set_version = [&](uint32_t id, int32_t ver) {
            bit_states_.at(id).version = static_cast<uint32_t>(ver);
        };
        host.empty_byte_array = [&]() -> uint32_t {
            if (!empty_bit_array_bytes_) empty_bit_array_bytes_ = bytes_.create(0);
            return empty_bit_array_bytes_;
        };
        host.new_byte_array = [&](int32_t len) -> uint32_t {
            if (len < 0) site.error(6, "System.OverflowException");
            if (len > (1 << 21)) site.error(7, "BitArray length budget exhausted");
            return bytes_.create(len);
        };
        host.array_length = [&](LinkedBitArray::ArrayHandle arr) -> uint32_t {
            if (!arr.id) site.error(6, "System.NullReferenceException");
            switch (arr.kind) {
            case LinkedBitArray::ArrayKind::Byte:
            case LinkedBitArray::ArrayKind::Bool:
                return bytes_.size(arr.id);
            case LinkedBitArray::ArrayKind::Int:
            case LinkedBitArray::ArrayKind::Object:
                return static_cast<uint32_t>(storage_.length(arr.id));
            case LinkedBitArray::ArrayKind::Matrix:
                return static_cast<uint32_t>(array_views_.matrix_length(storage_, arr.id));
            default:
                site.error(3, "invalid array length target");
            }
        };
        host.array_rank = [&](LinkedBitArray::ArrayHandle arr) -> int32_t {
            if (!arr.id) site.error(6, "System.NullReferenceException");
            if (arr.kind == LinkedBitArray::ArrayKind::Matrix) {
                const auto r = array_views_.matrix_rank(arr.id);
                return r ? static_cast<int32_t>(r) : 1;
            }
            return 1;
        };
        host.read_byte = [&](LinkedBitArray::ArrayHandle arr, uint32_t offset) -> uint8_t {
            if (!arr.id) site.error(6, "System.NullReferenceException");
            if (arr.kind == LinkedBitArray::ArrayKind::Byte || arr.kind == LinkedBitArray::ArrayKind::Bool) {
                return bytes_.read(arr.id, offset);
            }
            if (arr.kind == LinkedBitArray::ArrayKind::Int) {
                const uint32_t word = static_cast<uint32_t>(storage_.element(arr.id, offset >> 2u));
                return static_cast<uint8_t>((word >> ((offset & 3u) * 8u)) & 0xffu);
            }
            site.error(3, "invalid BitArray byte read");
        };
        host.write_byte = [&](LinkedBitArray::ArrayHandle arr, uint32_t offset, uint8_t value) {
            if (!arr.id) site.error(6, "System.NullReferenceException");
            if (arr.kind == LinkedBitArray::ArrayKind::Byte || arr.kind == LinkedBitArray::ArrayKind::Bool) {
                bytes_.write(arr.id, offset, value);
                return;
            }
            if (arr.kind == LinkedBitArray::ArrayKind::Int) {
                const uint32_t idx = offset >> 2u;
                const uint32_t shift = (offset & 3u) * 8u;
                uint32_t word = static_cast<uint32_t>(storage_.element(arr.id, idx));
                word = (word & ~(0xffu << shift)) | (static_cast<uint32_t>(value) << shift);
                storage_.set_element(arr.id, idx, interp::signed_bits(word));
                return;
            }
            site.error(3, "invalid BitArray byte write");
        };
        host.resource = [&](const Module& source, uint32_t key) -> uint32_t {
            return linked_resource_id(source, graph.image(), key, site);
        };

        LinkedManifest::Trace trace;
#ifdef NOVACLR_BCL_AUDIT
        trace = [&](const Method& caller, const Instruction& edge, const Method& callee, const char* event) {
            const auto offset = edge.il + (edge.constraint ? 6u : 0u);
            if (!event) {
                priority_trace(caller.type.c_str(), caller.name.c_str(), caller.token, offset, edge.op, edge.operand);
                return;
            }
            const auto* hash = graph.image().sha256.data();
            priority_linked(hash, caller.token, offset, edge.operand, hash, callee.token,
                            callee.type.c_str(), callee.name.c_str(), event);
        };
        const auto leave = [&](bool failed) {
            linked_event(frame, ins, graph.image(), target, failed ? "unwind" : "return");
            priority_trace(target.type.c_str(), target.name.c_str(), frame.function->method->token,
                           ins.il, failed ? 0x20001u : 0x20000u, target.token);
        };
        linked_event(frame, ins, graph.image(), target, "enter");
#endif
        const auto cleanup_created = [&]() {
            for (const auto id : created_ids) {
                bit_states_.erase(id);
                bit_array_bytes_.erase(id);
            }
        };

        LinkedBitArray::Outcome outcome{};
        try {
            outcome = graph.execute(receiver_id, call_args.data(), call_args.size(),
                                    strings_, remaining_, available, host, trace);
        } catch (const LinkedBitArray::Failure& failure) {
            cleanup_created();
            if (!construct) sync_bit_array_state(receiver_id);
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            auto fault = static_cast<const ir::Error&>(failure);
            fault.caller_image = plan_.image;
            fault.caller_token = frame.function->method->token;
            fault.caller_il = ins.il;
            const auto id = exception_id(fault.reason, site);
            auto& error = exception_types_.at(id - 1);
            error.arity = failure.has_actual ? 3 : (failure.parameter ? 2 : 1);
            error.parameter = failure.parameter;
            error.original = failure.message;
            uint32_t suffix = 0;
            if (failure.has_actual) {
                error.actual = {storage_.box(failure.actual), Kind::Object};
                suffix = integer_text(strings_, static_cast<uint32_t>(failure.actual));
            }
            error.message = exception_text(strings_, fault.reason, error.original, error.parameter, suffix);
            throw Raised{fault, id};
        } catch (const ir::Error& error) {
            cleanup_created();
            if (!construct) sync_bit_array_state(receiver_id);
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            if (error.image != &graph.image() || error.caller_image) throw;
            throw ir::Error{error.status, error.token, error.il_offset, error.reason, error.image,
                            plan_.image, frame.function->method->token, ins.il};
        } catch (...) {
            cleanup_created();
            if (!construct) sync_bit_array_state(receiver_id);
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            throw;
        }
        if (construct) sync_bit_array_state(receiver_id);
        else {
            sync_bit_array_state(receiver_id);
            for (const auto id : created_ids) sync_bit_array_state(id);
        }
#ifdef NOVACLR_BCL_AUDIT
        leave(false);
#endif
        frame.stack.resize(first);
        if (construct) {
            frame.stack.push_back({receiver_id, Kind::Object});
        } else if (!graph.returns_void()) {
            frame.stack.push_back(graph.returns_object() ? Value{outcome.bits, Kind::Object}
                                                         : Value{outcome.bits});
        }
    }
