    uint32_t trace_failure_text(const std::vector<Value>& args, bool assertion) {
        const size_t start = assertion ? 1u : 0u;
        std::u16string report = u"Fail: ";
        if (args.size() == start) report += u"false";
        else if (args.at(start).bits) report += strings_.text(args.at(start).bits);
        if (args.size() == start + 2 && args.back().bits) {
            report += u' ';
            report += strings_.text(args.back().bits);
        }
        return strings_.create(report);
    }

// Direct TraceListener calls do not require registration in Trace.Listeners.
// Resolve only exact, verified managed overrides. Base Flush, Close and
// Dispose(bool) return immediately when no corresponding slot is present.
    Value listener_dispatch(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
        using Op = ExceptionOp;
        const auto op = static_cast<Op>(call.id);
        CallbackFrame operation(callbacks_, receiver, args);
        const auto& targets = plan_.overrides.at(call.method);
        const auto type = storage_.type(receiver.bits);
        if (!targets.count(type)) site.error(5, "unsupported direct trace listener");
        const auto resolve = [&](uint32_t mask) -> uint32_t {
            const auto found = targets.find(type | mask);
            if (found == targets.end()) return 0;
            auto& methods = heap_.targets;
            if (std::find(methods.begin(), methods.end(), found->second) == methods.end())
                methods.push_back(found->second);
            return found->second;
        };
        if (op == Op::ListenerFlush || op == Op::ListenerClose) {
            const auto method = resolve(op == Op::ListenerFlush ? 0x80000000u : 0xc0000000u);
            if (method) enter(method, {receiver}, site);
            return {};
        }
        if (op == Op::ListenerDispose) {
            if (const auto method = resolve(0x20000000u)) enter(method, {receiver, {1}}, site);
            return {};
        }
        const auto send = [&](bool line, uint32_t message) {
            enter(resolve(line ? 0 : 0x40000000u), {receiver, {message, Kind::String}}, site);
        };
        if (op == Op::ListenerIndent) {
            auto& state = heap_.trace_state.at(receiver.bits);
            state.need_indent = false;
            uint32_t remaining = 65536;
            const auto write = [&](uint32_t spaces) {
                if (!remaining) site.error(7, "trace indentation limit");
                --remaining;
                send(false, spaces);
            };
            if (state.size == 4) {
                const auto spaces = strings_.create(u"    ");
                for (uint32_t i = 0; i < state.level; ++i) write(spaces);
            } else if (state.size) {
                const auto space = strings_.create(u" ");
                for (uint32_t i = 0; i < state.level && state.size; ++i)
                    for (uint32_t j = 0; j < state.size; ++j) write(space);
            }
            return {};
        }
        const auto append = [&](std::u16string& output, uint32_t id) {
            if (id) output += strings_.text(id);
        };
        if (op == Op::ListenerFail) {
            send(true, trace_failure_text(args, false));
            return {};
        }
        if (op == Op::ListenerWrite || op == Op::ListenerLine) {
            const bool line = op == Op::ListenerLine;
            auto message = join_object(args.at(0), site);
            if (args.size() == 2 && args.back().bits) {
                std::u16string combined(strings_.text(args.back().bits));
                combined += u": ";
                append(combined, message);
                message = strings_.create(combined);
            } else if (!message && call.signature.parameters.front().kind == Kind::Object) {
                if (!line) return {};
                message = strings_.create(u"");
            }
            send(line, message);
            return {};
        }
        if (args.at(0).bits) site.error(5, "unsupported trace event cache");
        const bool transfer = op == Op::ListenerTransfer;
        const auto event = transfer ? 4096u : args.at(2).bits;
        std::u16string header;
        append(header, args.at(1).bits);
        header += u' ';
        switch (event) {
        case 1: header += u"Critical"; break;
        case 2: header += u"Error"; break;
        case 4: header += u"Warning"; break;
        case 8: header += u"Information"; break;
        case 16: header += u"Verbose"; break;
        case 256: header += u"Start"; break;
        case 512: header += u"Stop"; break;
        case 1024: header += u"Suspend"; break;
        case 2048: header += u"Resume"; break;
        case 4096: header += u"Transfer"; break;
        default: append(header, integer_text(strings_, event)); break;
        }
        header += u": ";
        append(header, integer_text(strings_, args.at(transfer ? 2 : 3).bits));
        header += u" : ";
        send(false, strings_.create(header));
        uint32_t message = 0;
        if (transfer) {
            std::u16string text;
            append(text, args.at(3).bits);
            text += u", relatedActivityId=";
            char16_t guid[36]{};
            size_t length = 0;
            guids_.get(args.at(4).bits).try_format({}, guid, 36, length);
            text.append(guid, length);
            message = strings_.create(text);
        } else if (op == Op::ListenerEvent) {
            message = args.size() == 4 ? strings_.create(u"") : args.at(4).bits;
            if (args.size() == 6 && args.back().bits) {
                message = render_composite(CompositeOp::RawFormat, Kind::ObjectArray, {},
                                           {args.at(4), args.back()}, site).bits;
            }
        } else if (args.back().kind == Kind::ObjectArray && args.back().bits) {
            const auto count = storage_.length(args.back().bits);
            std::vector<uint32_t> values;
            for (int32_t i = 0; i < count; ++i)
                values.push_back(join_object(read_object_array(args.back(), i, site), site));
            message = strings_.join_array(values, u", ", 0, static_cast<uint32_t>(count));
        } else {
            message = join_object(args.back(), site);
            if (!message) message = strings_.create(u"");
        }
        send(true, message);
        return {};
    }
