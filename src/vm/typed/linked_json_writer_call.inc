#include "vm/typed/json_writer_extension.inc"

    // Included in Execution. Dispatches linked System.Text.Json.Utf8JsonWriter
    // and JsonWriterOptions calls through verified .NET 10.0.14 IL.
    LinkedJsonWriter::Host make_json_writer_host(Location site) {
        LinkedJsonWriter::Host host{strings_, chars_, bytes_, storage_, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}};
        host.empty_bytes = [this]() -> uint32_t {
            if (!empty_bytes_) empty_bytes_ = bytes_.create(0);
            return empty_bytes_;
        };
        host.new_buffer_owner = [this, site]() -> uint32_t {
            auto& entries = buffer_owners_.entries;
            if (entries.size() >= 4096) site.error(7, "buffer owner limit");
            buffer_owner::State state;
            state.ints = false;
            state.pooled = false;
            if (!empty_bytes_) empty_bytes_ = bytes_.create(0);
            state.array = empty_bytes_;
            state.capacity = 0;
            state.written = 0;
            entries.push_back(std::move(state));
            return static_cast<uint32_t>(entries.size());
        };
        host.read_buffer_owner = [this, site](uint32_t id, uint32_t& arr, uint32_t& written) {
            if (!id || id > buffer_owners_.entries.size()) site.error(3, "invalid buffer owner");
            const auto& state = buffer_owners_.entries[id - 1];
            if (state.ints || state.pooled) site.error(3, "inconsistent buffer owner type");
            arr = state.array;
            written = state.written;
        };
        host.write_buffer_owner = [this, site](uint32_t id, uint32_t arr, uint32_t written) {
            if (!id || id > buffer_owners_.entries.size()) site.error(3, "invalid buffer owner");
            auto& state = buffer_owners_.entries[id - 1];
            if (state.ints || state.pooled) site.error(3, "inconsistent buffer owner type");
            state.array = arr;
            state.capacity = arr ? bytes_.size(arr) : 0u;
            state.written = written;
        };
        host.stream_can_write = [this](uint32_t stream) -> bool {
            return memory_streams_.invoke(bytes_, stream, io_record::StreamOp::CanWrite, 0, 0, 0) != 0;
        };
        host.stream_write = [this](uint32_t stream, uint32_t arr, uint32_t offset, uint32_t count) {
            memory_streams_.invoke(bytes_, stream, io_record::StreamOp::Write, arr, offset, count);
        };
        host.stream_flush = [this](uint32_t stream) {
            memory_streams_.invoke(bytes_, stream, io_record::StreamOp::Flush, 0, 0, 0);
        };
        host.default_js_encoder = [this, site]() -> uint32_t {
            auto& cached = web_defaults_[web_encoder::JavaScript];
            if (cached) return cached;
            if (web_policies_.size() >= 512) site.error(7, "web encoder policy limit");
            web_encoder::Policy policy{web_encoder::JavaScript, false, {}};
            for (unsigned i = 0; i < 128; ++i) policy.allowed.set(i);
            web_policies_.push_back(policy);
            cached = static_cast<uint32_t>(web_policies_.size());
            return cached;
        };
        host.encoder_find_first = [this, site](uint32_t id, std::u16string_view text) -> int32_t {
            if (!id || id > web_policies_.size()) site.error(3, "invalid web encoder handle");
            const auto& policy = web_policies_[id - 1];
            const auto escapes_scalar = [&](uint32_t scalar) {
                if (policy.relaxed && scalar >= 0x10000u) {
                    // UnsafeRelaxedJsonEscaping permits astral scalars except private-use/noncharacters.
                    return (scalar >= 0xf0000u) || ((scalar & 0xffffu) >= 0xfffeu);
                }
                return policy.escapes(scalar);
            };
            for (size_t i = 0; i < text.size();) {
                web_charge(1, site);
                const auto item = web_encoder::decode(text.substr(i), true);
                if (item.malformed || escapes_scalar(item.scalar)) return static_cast<int32_t>(i);
                i += item.consumed;
            }
            return -1;
        };
        host.encoder_encode = [this, site](uint32_t id, std::u16string_view src, std::u16string& dst,
                                           int32_t& out_consumed, int32_t& out_written, bool final_block) -> int32_t {
            if (!id || id > web_policies_.size()) site.error(3, "invalid web encoder handle");
            const auto& policy = web_policies_[id - 1];
            const auto escapes_scalar = [&](uint32_t scalar) {
                if (policy.relaxed && scalar >= 0x10000u) {
                    return (scalar >= 0xf0000u) || ((scalar & 0xffffu) >= 0xfffeu);
                }
                return policy.escapes(scalar);
            };
            size_t consumed = 0, written = 0;
            int32_t status = 0; // OperationStatus.Done
            std::u16string escaped;
            while (consumed < src.size()) {
                web_charge(1, site);
                const auto item = web_encoder::decode(src.substr(consumed), final_block);
                if (!item.consumed) { status = 2; break; } // NeedMoreData
                const bool esc = item.malformed || escapes_scalar(item.scalar);
                escaped.clear();
                if (esc) policy.escape(item.malformed ? 0xfffdu : item.scalar, escaped);
                const size_t n = esc ? escaped.size() : item.consumed;
                if (n > dst.size() - written) { status = 1; break; } // DestinationTooSmall
                for (size_t k = 0; k < n; ++k) {
                    dst[written + k] = esc ? escaped[k] : src[consumed + k];
                }
                consumed += item.consumed;
                written += n;
            }
            out_consumed = static_cast<int32_t>(consumed);
            out_written = static_cast<int32_t>(written);
            return status;
        };
        host.json_resource = [this, site](const Module& source, uint32_t key) -> uint32_t {
            return linked_resource_id(source, source.image, key, site);
        };
#ifdef NOVACLR_BCL_AUDIT
        host.trace_il = [](const Image& from_img, const Method& caller, const Instruction& edge,
                           const Image& to_img, const Method& callee, const char* kind) {
            priority_linked(from_img.sha256.data(), caller.token, edge.il, edge.operand,
                            to_img.sha256.data(), callee.token,
                            callee.type.c_str(), callee.name.c_str(), kind);
        };
#endif
        return host;
    }

    Value invoke_linked_json_writer(Frame& frame, const Instruction& ins, const LinkedJsonWriter& graph,
                                    Value receiver, const std::vector<Value>& args, Location site) {
        if (frames_.size() >= depth_ || !remaining_) site.error(7, "JSON writer depth or fuel limit");
        const auto available = depth_ - static_cast<uint32_t>(frames_.size());
        auto host = make_json_writer_host(site);

        uint32_t recv_id = 0;
        if (graph.is_options()) {
            recv_id = slot(receiver, site).bits;
        } else if (!graph.is_ctor()) {
            site.nonnull(receiver);
            recv_id = receiver.bits;
        }

        const auto& sig = graph.binding().signature;
        std::vector<LinkedJsonWriter::Arg> mapped;
        mapped.reserve(args.size());
        for (size_t i = 0; i < args.size(); ++i) {
            const auto& v = args[i];
            const auto pk = sig.parameters.at(i).kind;
            LinkedJsonWriter::Arg a;
            if (pk == Kind::I64) {
                a.bits = v.numeric().bits;
            } else if (pk == Kind::ReadOnlyCharSpan) {
                if (v.stack_backed || v.frame) site.error(5, "JSON writer requires managed char span storage");
                a.bits = v.bits;
                a.index = v.index;
                a.count = v.count;
            } else {
                a.bits = v.bits;
            }
            mapped.push_back(a);
        }

#ifdef NOVACLR_BCL_AUDIT
        const auto& target = graph.target();
        const auto leave = [&](bool failed) {
            linked_event(frame, ins, graph.image(), target, failed ? "unwind" : "return");
            priority_trace(target.type.c_str(), target.name.c_str(), frame.function->method->token,
                           ins.il, failed ? 0x20001u : 0x20000u, target.token);
        };
        linked_event(frame, ins, graph.image(), target, "enter");
#else
        (void)frame;
        (void)ins;
#endif
        LinkedJsonWriter::Result res;
        try {
            res = graph.execute(linked_json_writers_, recv_id, mapped, host, remaining_, available);
        } catch (const LinkedJsonWriter::Failure& failure) {
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            auto fault = static_cast<const ir::Error&>(failure);
            fault.caller_image = plan_.image;
            fault.caller_token = frame.function->method->token;
            fault.caller_il = ins.il;
            const auto id = exception_id(fault.reason, site);
            auto& error = exception_types_.at(id - 1);
            error.parameter = failure.parameter;
            error.original = failure.message;
            error.source = failure.source;
            error.message = exception_text(strings_, fault.reason, error.original, error.parameter, 0);
            throw Raised{fault, id};
        } catch (const ir::Error& error) {
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            if (error.caller_image) throw;
            throw ir::Error{error.status, error.token, error.il_offset, error.reason, error.image,
                            plan_.image, frame.function->method->token, ins.il};
        }
#ifdef NOVACLR_BCL_AUDIT
        catch (...) {
            leave(true);
            throw;
        }
        leave(false);
#endif
        if (!graph.is_options() && !graph.is_ctor() && graph.target().name == "Reset") {
            const auto found = json_extension_slots_.find(recv_id);
            if (found != json_extension_slots_.end()) {
                auto& writer = json_writers_.get(found->second);
                writer.fragment = json_write::Writer::Fragment::None;
                writer.surrogate = 0;
                writer.carry.clear();
            }
        }
        if (graph.is_ctor()) return {static_cast<uint32_t>(res.bits), Kind::JsonWriter};
        if (graph.is_options() && res.options_modified) {
            write(receiver, {res.updated_options, Kind::JsonOptions}, site);
        }
        if (sig.result.kind == Kind::Void) return {};
        if (sig.result.kind == Kind::I64) return Value::from({Kind::I64, res.bits});
        return {static_cast<uint32_t>(res.bits), sig.result.kind, sig.result.token};
    }

    void dispose_linked_json_writer(Frame& frame, const Instruction& ins, Value receiver, Location site) {
        if (!linked_json_writers_.owns(receiver.bits)) site.error(3, "invalid linked JSON writer handle");
        const auto* disposer = linked_json_writers_.get_writer(receiver.bits).disposer;
        if (!disposer) site.error(5, "missing verified JSON writer Dispose graph");
        (void)invoke_linked_json_writer(frame, ins, *disposer, receiver, {}, site);
    }
