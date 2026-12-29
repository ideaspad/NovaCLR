    // Invocation-local stores. Encoders snapshot mutable settings at construction.
    std::deque<web_encoder::Policy> web_policies_;
    std::vector<std::vector<Value>> web_ranges_;
    uint32_t web_empty_ranges_ = 0;
    uint32_t web_defaults_[5]{};
    uint32_t web_slots_ = 0;
    uint32_t web_budget_ = 1u << 24;

    void web_charge(size_t n, Location site) {
        if (n > web_budget_) site.error(7, "web encoder work limit");
        web_budget_ -= static_cast<uint32_t>(n);
    }

    Value web_ranges_create(int32_t count, Location site) {
        if (count < 0) site.error(6, "System.OverflowException");
        if (web_ranges_.size() >= 4096 || static_cast<uint32_t>(count) > 65536 - web_slots_)
            site.error(7, "web encoder range array limit");
        web_slots_ += count;
        web_ranges_.emplace_back(count, Value{0, Kind::UnicodeRange});
        return {static_cast<uint32_t>(web_ranges_.size()), Kind::UnicodeRangeArray};
    }

    Value& web_range(uint32_t id, int32_t index, Location site) {
        auto& ranges = web_ranges_.at(id - 1);
        if (static_cast<uint32_t>(index) >= ranges.size()) site.error(6, "System.IndexOutOfRangeException");
        return ranges[index];
    }

    [[noreturn]] void web_invalid(const char16_t* parameter, Location site, bool range = false) {
        const auto reason = range ? "System.ArgumentOutOfRangeException" : "System.ArgumentNullException";
        const auto id = exception_id(reason, site);
        auto& record = exception_types_.at(id - 1);
        record.parameter = strings_.create(parameter);
        record.message = exception_text(strings_, reason, 0, record.parameter, 0);
        throw Raised{{6, site.token, site.il, reason}, id};
    }

    void web_configure(web_encoder::Policy& policy, Kind kind, Value arg, bool allow,
                       bool constructing, Location site) {
        const auto apply = [&](Value range) {
            if (!range.bits) web_invalid(u"range", site);
            web_charge(range.count, site);
            for (uint32_t i = 0; i < range.count; ++i) policy.allowed.set(range.index + i, allow);
        };
        switch (kind) {
        case Kind::I32:
            policy.allowed.set(arg.bits & 0xffff, allow);
            break;
        case Kind::UnicodeRange:
            apply(arg);
            break;
        case Kind::UnicodeRangeArray:
            if (!arg.bits) web_invalid(constructing ? u"allowedRanges" : u"ranges", site);
            web_charge(web_ranges_.at(arg.bits - 1).size(), site);
            for (const auto& item : web_ranges_.at(arg.bits - 1)) apply(item);
            break;
        case Kind::WebEncoder:
            if (!arg.bits) web_invalid(policy.family == web_encoder::Settings ? u"other" : u"settings", site);
            policy.allowed = web_policies_.at(arg.bits - 1).allowed;
            break;
        case Kind::CharArray:
            if (!arg.bits) web_invalid(u"characters", site);
            web_charge(chars_.size(arg.bits), site);
            for (const auto ch : chars_.array(arg.bits)) policy.allowed.set(ch, allow);
            break;
        case Kind::IntEnumerable:
            if (!arg.bits) web_invalid(u"codePoints", site);
            try {
                sequence_query(sequence_source(arg, site), site).for_each([&](int32_t point) {
                    web_charge(1, site);
                    if (static_cast<uint32_t>(point) < 65536) policy.allowed.set(point);
                    return true;
                });
            } catch (const linq::QueryError& e) {
                site.error(6, e.type);
            }
            break;
        default: site.error(3, "invalid web encoder configuration");
        }
    }

    Value web_span(const web_encoder::Policy& policy, web_encoder::Op op,
                   const std::vector<Value>& args, Location site) {
        const bool find = op == web_encoder::Op::FindUtf8;
        const bool utf8 = op != web_encoder::Op::Encode;
        const auto src = args[0];
        const auto dst = find ? Value{} : args[1];
        const bool final_block = find || args[4].bits;
        if (src.stack_backed || src.frame || dst.stack_backed || dst.frame || dst.read_only)
            site.error(5, "unsupported web encoder storage");
        if (src.bits == dst.bits && src.count && dst.count &&
            src.index < uint64_t{dst.index} + dst.count && dst.index < uint64_t{src.index} + src.count)
            site.error(5, "overlapping web encoder spans");
        const auto text = utf8 ? std::u16string_view{} : chars_.view(src.bits, src.index, src.count, strings_);
        uint32_t consumed = 0, written = 0, status = 0;
        std::u16string escaped;
        while (consumed < src.count) {
            web_charge(1, site);
            uint8_t bytes[4]{};
            CodecScalar item;
            if (utf8) {
                const auto n = std::min(4u, src.count - consumed);
                for (uint32_t i = 0; i < n; ++i) bytes[i] = bytes_.read(src.bits, src.index + consumed + i);
                item = codec_scalar(CodecFormat::Utf8, bytes, n, final_block);
            } else item = web_encoder::decode(text.substr(consumed), final_block);
            if (!item.consumed) { status = 2; break; }
            const bool escape = item.malformed || policy.escapes(item.scalar);
            if (find) {
                if (escape) return {consumed};
                consumed += item.consumed;
                continue;
            }
            // The protocol commits a whole scalar or leaves it for the next call.
            escaped.clear();
            if (escape) policy.escape(item.malformed ? 0xfffd : item.scalar, escaped);
            const auto n = escape ? static_cast<uint32_t>(escaped.size()) : item.consumed;
            if (n > dst.count - written) { status = 1; break; }
            for (uint32_t i = 0; i < n; ++i) {
                const auto at = dst.index + written + i;
                if (utf8) bytes_.write(dst.bits, at, escape ? static_cast<uint8_t>(escaped[i]) : bytes[i]);
                else chars_.write(dst.bits, at, escape ? escaped[i] : text[consumed + i]);
            }
            consumed += item.consumed;
            written += n;
        }
        if (find) return Value::number(-1);
        write(args[2], {consumed}, site);
        write(args[3], {written}, site);
        return {status};
    }

    Value web_text(const web_encoder::Policy& policy, const Call& call, const std::vector<Value>& args,
                   Location site) {
        const bool writer = args.size() != 1;
        const auto input = args[writer ? 1 : 0];
        if (args.size() == 2) site.nonnull(input);
        if (writer && !args[0].bits) web_invalid(u"output", site);
        if (!input.bits) web_invalid(u"value", site);
        std::u16string_view text = writer && call.signature.parameters[1].kind == Kind::CharArray
            ? chars_.array(input.bits) : std::u16string_view(strings_.text(input.bits));
        if (args.size() == 4) {
            if (args[2].bits > text.size()) web_invalid(u"startIndex", site, true);
            if (args[3].bits > text.size() - args[2].bits) web_invalid(u"characterCount", site, true);
            text = text.substr(args[2].bits, args[3].bits);
        }
        web_charge(text.size(), site);
        std::u16string output;
        size_t prefix = 0;
        for (size_t i = 0; i < text.size();) {
            const auto item = web_encoder::decode(text.substr(i), true);
            if (item.malformed || policy.escapes(item.scalar)) {
                output.append(text.substr(prefix, i - prefix));
                policy.escape(item.scalar, output);
                prefix = i + item.consumed;
                if (output.size() > (1u << 20)) site.error(7, "web encoder string limit");
            }
            i += item.consumed;
        }
        if (!prefix && !writer) return input;
        output.append(text.substr(prefix));
        const auto id = strings_.create(output);
        if (!writer) return {id, Kind::String};
        io_writers_.invoke(args[0].bits, io_record::WriteString, builders_, strings_, chars_, id, 0, 0, {});
        return {};
    }

    Value web_operation(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
        using Op = web_encoder::Op;
        const auto op = static_cast<Op>(call.id);
        if (op == Op::EmptyRanges) {
            if (!web_empty_ranges_) web_empty_ranges_ = web_ranges_create(0, site).bits;
            return {web_empty_ranges_, Kind::UnicodeRangeArray};
        }
        if (op <= Op::Create) {
            const auto family = op == Op::Construct ? web_encoder::Settings : call.signature.result.token;
            const bool relaxed = op == Op::Relaxed;
            const bool shared = relaxed || op == Op::Default;
            auto& cached = web_defaults_[relaxed ? 0 : family];
            if (shared && cached) return {cached, Kind::WebEncoder};
            if (web_policies_.size() >= 512) site.error(7, "web encoder policy limit");
            web_encoder::Policy policy{family, relaxed, {}};
            if (relaxed) policy.allowed.set();
            else if (shared) {
                for (unsigned i = 0; i < 128; ++i) policy.allowed.set(i);
            } else if (!args.empty()) {
                web_configure(policy, call.signature.parameters[0].kind, args[0], true, true, site);
            }
            web_policies_.push_back(policy);
            const auto id = static_cast<uint32_t>(web_policies_.size());
            if (shared) cached = id;
            return {id, Kind::WebEncoder};
        }
        site.nonnull(receiver);
        auto& policy = web_policies_.at(receiver.bits - 1);
        switch (op) {
        case Op::Allow: case Op::Forbid:
            web_configure(policy, call.signature.parameters[0].kind, args[0], op == Op::Allow, false, site);
            return {};
        case Op::Clear: policy.allowed.reset(); return {};
        case Op::Points:
            return {int_queries_.create(LinqOp::Where, receiver.numeric(), {}), Kind::IntEnumerable};
        case Op::Maximum:
            return {policy.family == web_encoder::Html ? 8u : policy.family == web_encoder::Url ? 9u : 6u};
        case Op::WillEncode:
            if (args[0].bits > 0x10ffff || args[0].bits - 0xd800u < 2048)
                web_invalid(u"value", site, true);
            return Value::number(policy.escapes(args[0].bits));
        case Op::Encode:
            if (args.size() < 5) return web_text(policy, call, args, site);
            [[fallthrough]];
        case Op::FindUtf8: case Op::EncodeUtf8:
            return web_span(policy, op, args, site);
        default: site.error(3, "invalid web encoder operation");
        }
    }
