        case Builtin::JsonWriter: try {
            using Op = json_write::Op;
            using io_record::BadArgument;
            const auto op = static_cast<Op>(call.id);
            auto& pool = json_writers_;
            if (call.owner == json_write::options) {
                auto cfg = pool.configurations.at(slot(receiver, site).bits);
                if (args.empty()) return {cfg.read(op, strings_), call.signature.result.kind};
                cfg.set(op, args.at(0).bits, strings_);
                write(receiver, {pool.snapshot(cfg), Kind::JsonOptions}, site);
                return {};
            }
            const auto input = [&](const Value& source) {
                if (source.stack_backed || source.frame) site.error(5, "JSON input requires managed span storage");
                if (source.count > 1048576) site.error(7, "JSON byte input limit");
                std::vector<uint8_t> data(source.count);
                for (uint32_t j = 0; j < source.count; ++j) data[j] = bytes_.read(source.bits, source.index + j);
                return data;
            };
            const auto text = [&](size_t index, bool comment = false) -> std::string {
                const auto& source = args.at(index);
                std::u16string decoded;
                std::u16string_view chars;
                switch (call.signature.parameters.at(index).kind) {
                case Kind::JsonText:
                    if (!source.bits) return {};
                    chars = strings_.text(source.bits);
                    return json_write::ascii(chars);
                case Kind::String:
                    if (!source.bits) throw BadArgument{"System.ArgumentNullException",
                        op == Op::Encode || comment ? u"value" : u"propertyName"};
                    chars = strings_.text(source.bits);
                    break;
                case Kind::ReadOnlyCharSpan:
                    chars = chars_.view(source.bits, source.index, source.count, strings_);
                    break;
                case Kind::ReadOnlyByteSpan:
                    decoded = json_write::decode(input(source));
                    chars = decoded;
                    break;
                default: site.error(3, "invalid JSON input");
                }
                return comment ? json_write::comment_text(chars) : json_write::escape(chars, op == Op::Encode && source.kind != Kind::ReadOnlyByteSpan);
            };
            if (op == Op::Encode) {
                if (args.at(1).bits) site.error(5, "custom JSON encoder");
                const auto escaped = text(0);
                return {strings_.create(std::u16string(escaped.begin(), escaped.end())), Kind::JsonText};
            }
            if (call.owner == json_write::text) {
                const auto id = slot(receiver, site).bits;
                if (op == Op::EncodedBytes) {
                    const auto encoded = id ? json_write::ascii(strings_.text(id)) : std::string{};
                    const auto size = static_cast<uint32_t>(encoded.size());
                    const auto bytes = bytes_.create(static_cast<int32_t>(size));
                    for (uint32_t i = 0; i < size; ++i) bytes_.write(bytes, i, static_cast<uint8_t>(encoded[i]));
                    return {bytes, Kind::ReadOnlyByteSpan, 0, 0, true, size};
                }
                if (op == Op::Value) return {id ? id : strings_.create(u""), Kind::String};
                const auto other = args.at(0).bits;
                return Value::number(id == other || (id && other && strings_.text(id) == strings_.text(other)));
            }
            const auto destination = [&](uint32_t stream) {
                if (!stream) throw BadArgument{"System.ArgumentNullException", u"utf8Json"};
                if (!memory_streams_.invoke(bytes_, stream, io_record::StreamOp::CanWrite, 0, 0, 0))
                    throw BadArgument{"System.ArgumentException", {}};
                return stream;
            };
            if (op == Op::Create) return {pool.create(destination(args.at(0).bits), args.at(1).bits), Kind::JsonWriter};
            const auto writer_id = borrow_json_writer(receiver.bits, site);
            auto& w = pool.get(writer_id);
            switch (op) {
            case Op::Depth: return {w.depth()};
            case Op::Committed: return Value::from({Kind::I64, w.committed});
            case Op::Pending: return {static_cast<uint32_t>(w.pending.size())};
            case Op::Options: return {w.config, Kind::JsonOptions};
            case Op::Dispose: case Op::Flush:
                pool.flush(receiver.bits, bytes_, memory_streams_, op == Op::Dispose);
                return {};
            case Op::Reset: {
                if (!w.stream) throw BadArgument{"System.ObjectDisposedException", {}};
                const auto stream = args.empty() ? w.stream : destination(args[0].bits);
                const auto config = w.config;
                w = json_write::Writer{};
                w.stream = stream;
                w.config = config;
                return {};
            }
            default: break;
            }
            if (op == Op::Raw || op == Op::Segment || op == Op::Base64Segment) {
                const auto& first = args.at(0);
                const auto type = call.signature.parameters.front().kind;
                std::u16string_view units;
                std::vector<uint8_t> bytes;
                if (type == Kind::String) {
                    if (!first.bits) throw BadArgument{"System.ArgumentNullException", u"json"};
                    units = strings_.text(first.bits);
                } else if (type == Kind::ReadOnlyCharSpan) {
                    units = chars_.view(first.bits, first.index, first.count, strings_);
                } else bytes = input(first);
                const auto& cfg = pool.configurations.at(w.config);
                if (op == Op::Raw) {
                    auto raw = type == Kind::ReadOnlyByteSpan ? std::string(bytes.begin(), bytes.end()) : json_dom::utf8(units);
                    if (raw.empty()) throw BadArgument{"System.ArgumentException", {}};
                    if (!args.at(1).bits) {
                        json_dom::Pool validation;
                        validation.parse(raw, 0, true);
                    }
                    w.append(op, cfg, false, {}, std::move(raw), pool.budget);
                } else {
                    using Fragment = json_write::Writer::Fragment;
                    const auto kind = op == Op::Base64Segment ? Fragment::Base64 :
                                      type == Kind::ReadOnlyByteSpan ? Fragment::Bytes : Fragment::Characters;
                    w.segment(cfg, kind, units, std::move(bytes), args.at(1).bits != 0, pool.budget);
                }
                publish_json_writer(receiver.bits, writer_id, op, site);
                return {};
            }
            const bool named = args.size() == 2 || (!args.empty() &&
                (op == Op::Object || op == Op::Array || op == Op::Name || op == Op::Null));
            auto key = named ? text(0) : std::string{};
            const auto source = args.empty() ? Value{} : args.back();
            const auto wide = source.numeric();
            std::string value;
            switch (op) {
            case Op::Null: value = "null"; break;
            case Op::Bool: value = source.bits ? "true" : "false"; break;
            case Op::String:
                value = !source.bits && call.signature.parameters.back().kind == Kind::String ?
                    "null" : '"' + text(args.size() - 1) + '"';
                break;
            case Op::Comment: value = text(0, true); break;
            case Op::Binary: value = '"' + json_write::base64(input(source)) + '"'; break;
            case Op::Signed: value = std::to_string(static_cast<int32_t>(source.bits)); break;
            case Op::Unsigned: value = std::to_string(source.bits); break;
            case Op::Wide: value = std::to_string(static_cast<int64_t>(wide.bits)); break;
            case Op::UWide: value = std::to_string(wide.bits); break;
            case Op::Decimal: {
                const auto decimal = decimals_.format(source.bits);
                value = json_write::ascii(decimal);
                break;
            }
            case Op::Guid: {
                char16_t formatted[36]{};
                size_t count = 0;
                guids_.get(source.bits).try_format({}, formatted, 36, count);
                value = '"' + json_write::ascii({formatted, count}) + '"';
                break;
            }
            case Op::Date: value = '"' + json_write::date_text(date_output(wide, u"O", offsets_)) + '"'; break;
            case Op::Real: {
                const auto number = builder_scalar(wide.kind == Kind::F32 ? 12 : 13, wide.bits);
                if (number == u"NaN" || number == u"Infinity" || number == u"-Infinity")
                    throw BadArgument{"System.ArgumentException", {}};
                value = json_write::ascii(number);
                break;
            }
            default: break;
            }
            w.append(op, pool.configurations.at(w.config), named, std::move(key), std::move(value), pool.budget);
            publish_json_writer(receiver.bits, writer_id, op, site);
            return {};
        } catch (const json_dom::Error& error) {
            const auto id = exception_id(error.type, site);
            if (error.parameter) exception_types_.at(id - 1).parameter = strings_.create(error.parameter);
            throw Raised{{6, site.token, site.il, error.type}, id};
        } catch (const io_record::BadArgument& error) {
            const auto id = exception_id(error.type, site);
            if (!error.name.empty()) exception_types_.at(id - 1).parameter = strings_.create(error.name);
            throw Raised{{6, site.token, site.il, error.type}, id};
        }
