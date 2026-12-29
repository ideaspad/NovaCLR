// Included inside class Execution by linked_execute.inc.
// Runtime helpers for System.Int128 / System.UInt128 original CoreLib IL execution.

    struct LinkedHashWrite {
        const LinkedFunction* initializer;
        uint32_t token;
        uint32_t seed = 0;
        bool written = false;
    };
    LinkedHashWrite* linked_hash_write_ = nullptr;

    struct WideBoxEntry {
        uint8_t tag;
        uint64_t lo;
        uint64_t hi;
    };
    std::vector<WideBoxEntry> linked_wide_boxes_;

    struct WideSpanInit {
        Value ref{};
        uint32_t length = 0;
        uint8_t mask = 0;
    };
    std::map<uint32_t, WideSpanInit> linked_wide_span_inits_;

    static std::u16string linked_wide_decimal_text(bool is_signed, uint64_t lo, uint64_t hi) {
        bool negative = false;
        if (is_signed && (hi >> 63)) {
            negative = true;
            lo = ~lo + 1;
            hi = ~hi + (lo == 0 ? 1u : 0u);
        }
        uint32_t w[4] = {
            static_cast<uint32_t>(lo),
            static_cast<uint32_t>(lo >> 32),
            static_cast<uint32_t>(hi),
            static_cast<uint32_t>(hi >> 32),
        };
        std::u16string digits;
        do {
            uint64_t rem = 0;
            for (int i = 3; i >= 0; --i) {
                const uint64_t cur = (rem << 32) | w[i];
                w[i] = static_cast<uint32_t>(cur / 10);
                rem = cur % 10;
            }
            digits.push_back(static_cast<char16_t>(u'0' + rem));
        } while (w[0] | w[1] | w[2] | w[3]);
        if (negative) digits.push_back(u'-');
        std::reverse(digits.begin(), digits.end());
        return digits;
    }

    Value linked_wide_source(Value address, Kind expected, Location site) {
        if (address.kind != Kind::NativeAddress || !address.frame || address.field ||
            address.stack_backed || address.list_span || address.sql_present)
            site.error(3, "invalid linked wide integer receiver");
        auto self = slot(address, site);
        if (self.kind == Kind::NativePair) {
            if (!address.read_only || !address.bits || address.bits > 2)
                site.error(3, "invalid linked 128-bit tuple receiver");
            self = self.bits ? wide_pairs_.at(self.bits - 1).at(address.bits - 1) : Value{0, expected};
        } else if (address.bits != 1 || address.high || address.count) {
            site.error(3, "invalid linked wide integer address");
        }
        if (self.kind != expected) site.error(3, "invalid linked wide integer storage");
        return self;
    }

    Value& linked_wide_output(Value address, Kind expected, Location site) {
        if (address.kind != Kind::NativeAddress || address.bits != 1 || !address.frame ||
            address.read_only || address.field || address.high || address.count ||
            address.stack_backed || address.list_span || address.sql_present)
            site.error(3, "invalid wide integer output borrow");
        auto& out = slot(address, site);
        if (out.kind != expected) site.error(3, "invalid wide integer output slot");
        return out;
    }

    void linked_hash_seed(Frame& frame, const Instruction& ins, const LinkedEdge& edge, Location site) {
        // Share the resolved CoreLib static with direct HashCode.Combine calls.
        // Publish only after the initializer returns successfully.
        if (!state_.arrays || !plan_.dependencies || !frame.function->origin ||
            !plan_.dependencies->contains_image(*frame.function->origin))
            site.error(3, "invalid HashCode storage");
        if (ins.op == 0x80) {
            if (!linked_hash_write_ || linked_hash_write_->initializer != frame.linked ||
                linked_hash_write_->token != ins.operand || linked_hash_write_->written ||
                !frame.linked->wide_int_hash_helper() || frame.function->method->name != ".cctor")
                site.error(3, "invalid hash seed store");
            const auto value = frame.pop();
            if (value.kind != Kind::I32) site.error(3, "invalid hash seed value");
            linked_hash_write_->seed = static_cast<uint32_t>(value.bits);
            linked_hash_write_->written = true;
            return;
        }
        if (ins.op != 0x7e || !edge.target || !edge.target->wide_int_hash_helper() ||
            edge.target->module != frame.linked->module || edge.target->function.owner != frame.function->owner ||
            edge.target->function.method->name != ".cctor" || linked_hash_write_)
            site.error(3, "invalid hash seed load");
        auto& storage = state_.arrays->framework().wide_fields(*frame.function->origin, frame.function->owner);
        if (!storage.values.count(ins.operand)) {
            LinkedHashWrite pending{edge.target, ins.operand};
            struct Reset {
                LinkedHashWrite*& writes;
                ~Reset() { writes = nullptr; }
            } reset{linked_hash_write_};
            linked_hash_write_ = &pending;
            linked_call(frame, ins, site, *edge.target);
            if (!pending.written) site.error(3, "missing hash seed initialization");
            storage.values[ins.operand] = {pending.seed, 0u, 0u, 0u};
        }
        frame.stack.push_back({storage.values.at(ins.operand)[0]});
    }

    void linked_wide_span_store(Frame& frame, const LinkedEdge& edge, Value field, Value self, Location site) {
        auto& dest = linked_record_destination(frame, self, site);
        auto& init = linked_wide_span_inits_[frame.id];
        if (edge.field == LinkedField::SpanReference) {
            if (init.mask & 1u) site.error(3, "repeated wide span reference");
            if (field.kind == Kind::StackPtr) {
                if (field.read_only || field.index > blocks_.size(field.bits))
                    site.error(3, "invalid wide span stack pointer");
                Value ref{field.bits, Kind::LinkedU32Reference, field.index, 0, false, 0};
                ref.stack_backed = true;
                init.ref = ref;
            } else if (field.kind == Kind::LinkedU32Reference && field.stack_backed) {
                if (frame.linked->receiver == linked_wide_span_address && field.read_only)
                    site.error(3, "readonly wide span reference");
                init.ref = field;
            } else {
                site.error(3, "invalid wide span reference field");
            }
            init.mask |= 1u;
        } else if (edge.field == LinkedField::SpanLength) {
            if ((init.mask & 2u) || field.kind != Kind::I32 || field.integer() < 0)
                site.error(3, "invalid wide span length field");
            init.length = field.bits;
            init.mask |= 2u;
        } else {
            site.error(3, "invalid wide span field store");
        }
        if (init.mask == 3u) {
            const uint64_t bytes = uint64_t{init.length} * 4;
            if (uint64_t{init.ref.index} + bytes > blocks_.size(init.ref.bits))
                site.error(3, "wide span exceeds stack block");
            if (frame.function->signature.parameters.front() != Type{Kind::StackPtr} &&
                init.length > init.ref.count)
                site.error(3, "wide span slice exceeds source span");
            Value built = init.ref;
            built.kind = Kind::LinkedU32Span;
            built.count = init.length;
            built.read_only = (frame.linked->receiver == linked_wide_ro_span_address);
            dest = built;
            linked_wide_span_inits_.erase(frame.id);
        }
    }

    void linked_wide_tuple_store(Frame& frame, const LinkedEdge& edge, Value field, Value self, Location site) {
        auto& dest = linked_record_destination(frame, self, site);
        const uint8_t tag = frame.linked->arguments.declaring.at(0);
        const Kind expected = tag == linked_int128_tag ? Kind::Int128Bits : Kind::UInt128Bits;
        const bool first = edge.field == LinkedField::TupleItem1;
        if ((!first && edge.field != LinkedField::TupleItem2) || field.kind != expected ||
            field.frame || field.field || field.read_only || field.stack_backed ||
            field.list_span || field.sql_present)
            site.error(3, "invalid wide tuple field store");
        const uint32_t bit = first ? 1u : 2u;
        if (dest.kind != Kind::Void || (dest.count & bit))
            site.error(3, "repeated wide tuple field");
        if (!dest.bits) {
            if (wide_pairs_.size() >= 65536) site.error(7, "wide integer pair storage limit");
            wide_pairs_.push_back({Value{0, expected}, Value{0, expected}});
            dest.bits = static_cast<uint32_t>(wide_pairs_.size());
        }
        wide_pairs_.at(dest.bits - 1).at(first ? 0u : 1u) = field;
        dest.count |= bit;
        if (dest.count == 3u) {
            dest = {dest.bits, Kind::NativePair};
        }
    }
