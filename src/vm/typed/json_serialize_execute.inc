        case Builtin::JsonSerializer: try {
            using Op = json_ser::Op;
            using Stream = io_record::StreamOp;
            using json_dom::Error;
            using json_dom::malformed;
            const auto op = static_cast<Op>(call.id & 255u);
            auto tag = static_cast<uint8_t>(call.id >> 8);
            if (op == Op::Policy) return {tag, Kind::JsonNaming};
            if (op == Op::Convert) {
                if (!args.at(0).bits) {
                    if (receiver.bits == 1) return {0, Kind::String};
                    throw Error{"System.ArgumentNullException", u"name"};
                }
                return {strings_.create(json_ser::convert(strings_.text(args[0].bits), receiver.bits)), Kind::String};
            }
            if (op == Op::Property || op == Op::Key) {
                const auto policy = xml_settings_.json_policy(receiver.bits, op == Op::Key, !args.empty(),
                                                               args.empty() ? 0 : args.at(0).bits);
                if (args.empty()) return {policy, Kind::JsonNaming};
                return {};
            }
            if (op == Op::Copy) {
                const auto writer = borrow_json_writer(args.at(0).bits, site);
                if (!writer) throw Error{"System.ArgumentNullException", u"writer"};
                if (call.owner == json_tree::node) {
                    json_nodes_.check(json_documents_, receiver.bits, false);
                    json_tree::Format format;
                    format.number = xml_settings_.json_config(args.at(1).bits, false).number;
                    json_dom::Pool doc;
                    const auto id = doc.parse(json_dom::utf8(json_nodes_.serialize(receiver.bits, format)), 0, true);
                    json_ser::transfer(json_writers_, writer, doc, id, false);
                } else {
                    const auto id = call.owner == json_dom::doc ? receiver.bits : slot(receiver, site).bits;
                    json_ser::transfer(json_writers_, writer, json_documents_, id, call.owner == json_dom::property);
                }
                publish_json_writer(args.at(0).bits, writer, json_write::Op::String, site);
                return {};
            }
            const auto& arg = args.at(op == Op::Stream || op == Op::Writer ? 1 : 0);
            const bool boxed = !tag;
            if (boxed) {
                const auto id = args.at(args.size() - 2).bits;
                if (!id) throw Error{"System.ArgumentNullException", op == Op::Read ? u"returnType" : u"inputType"};
                if (id == static_cast<uint32_t>(Kind::I32)) tag = 8;
                else if (id == static_cast<uint32_t>(Kind::Boolean)) tag = 2;
                else if (id == static_cast<uint32_t>(Kind::String)) tag = 14;
                else site.error(5, "unsupported JSON runtime type");
            }
            const auto input = call.signature.parameters.front();
            if (op == Op::Writer && !args.at(0).bits) throw Error{"System.ArgumentNullException", u"writer"};
            if (op == Op::Stream && !args.at(0).bits) throw Error{"System.ArgumentNullException", u"utf8Json"};
            if (op == Op::Read && !arg.bits) {
                if (input.kind == Kind::String) throw Error{"System.ArgumentNullException", u"json"};
                if (input == json_dom::doc) throw Error{"System.ArgumentNullException", u"document"};
                if (input == io_record::stream_type) throw Error{"System.ArgumentNullException", u"utf8Json"};
            }
            const auto cfg = xml_settings_.json_config(args.back().bits);
            if (op != Op::Read) {
                uint64_t bits = arg.numeric().bits;
                if (boxed && arg.bits) {
                    if (tag == 14) {
                        if (arg.kind != Kind::String) throw Error{"System.ArgumentException"};
                    } else {
                        const auto kind = tag == 8 ? Kind::I32 : Kind::Boolean;
                        if (arg.kind != Kind::Object || !storage_.boxed(arg.bits, kind)) throw Error{"System.ArgumentException"};
                        bits = static_cast<uint32_t>(storage_.unbox(arg.bits, kind));
                    }
                }
                std::u16string text;
                if (!arg.bits && boxed && tag != 14) malformed();
                if (!arg.bits && tag == 14) text = u"null";
                else if (tag == 14) json_tree::quote(text, strings_.text(arg.bits));
                else if (tag == 3) json_tree::quote(text, std::u16string(1, static_cast<char16_t>(bits)));
                else if (tag == 2) text = bits ? u"true" : u"false";
                else {
                    const auto number = builder_scalar(tag, bits);
                    const bool special = json_ser::special(number);
                    if (special && !(cfg.number & 6u)) throw Error{"System.ArgumentException"};
                    if (special || (cfg.number & 2u)) json_tree::quote(text, number);
                    else text = number;
                }
                if (op == Op::Text) return {strings_.create(text), Kind::String};
                auto encoded = json_dom::utf8(text);
                if (op == Op::Writer) {
                    const auto writer = borrow_json_writer(args[0].bits, site, true);
                    auto& target = json_writers_.get(writer);
                    const auto& settings = json_writers_.configurations.at(target.config);
                    target.append(json_write::Op::String, settings, false, {}, std::move(encoded), json_writers_.budget);
                    json_writers_.flush(writer, bytes_, memory_streams_, false);
                    publish_json_writer(args[0].bits, writer, json_write::Op::String, site, true);
                    return {};
                }
                if (op == Op::Bytes || op == Op::Stream) {
                    const auto count = static_cast<uint32_t>(encoded.size());
                    const auto buffer = bytes_.create(static_cast<int32_t>(count));
                    for (uint32_t i = 0; i < count; ++i) bytes_.write(buffer, i, static_cast<uint8_t>(encoded[i]));
                    if (op == Op::Bytes) return {buffer, Kind::ByteArray};
                    try {
                        memory_streams_.invoke(bytes_, args[0].bits, Stream::Write, buffer, 0, count);
                    } catch (const io_record::BadArgument& error) {
                        throw Error{error.type};
                    }
                    return {};
                }
                auto id = json_documents_.parse(std::move(encoded), 0, op != Op::Document);
                if (op == Op::Node) id = json_nodes_.convert(json_documents_, id, 0);
                return {id, call.signature.result.kind};
            }
            auto id = arg.bits;
            if (input.kind == Kind::JsonReaderAddress) {
                auto cursor = json_readers_.state(slot(arg, site).bits);
                id = json_readers_.parse(cursor, json_documents_, true);
                write(arg, {json_readers_.save(cursor), Kind::JsonReader}, site);
            } else if (input != json_dom::doc && input != json_dom::element) {
                std::string data;
                if (input == json_tree::node) {
                    data = arg.bits ? json_dom::utf8(json_nodes_.serialize(arg.bits)) : "null";
                } else if (input.kind == Kind::String) data = json_dom::utf8(strings_.text(arg.bits));
                else if (input.kind == Kind::ReadOnlyCharSpan) {
                    data = json_dom::utf8(chars_.view(arg.bits, arg.index, arg.count, strings_));
                } else if (input.kind == Kind::ReadOnlyByteSpan) {
                    if (arg.frame || arg.stack_backed) site.error(5, "JSON requires managed byte input");
                    if (arg.count > 1048576) site.error(7, "JSON input limit");
                    for (uint32_t i = 0; i < arg.count; ++i)
                        data += static_cast<char>(bytes_.read(arg.bits, arg.index + i));
                } else if (input == io_record::stream_type) {
                    try {
                        const auto length = memory_streams_.invoke(bytes_, arg.bits, Stream::Length, 0, 0, 0);
                        const auto position = memory_streams_.invoke(bytes_, arg.bits, Stream::Position, 0, 0, 0);
                        const auto count = position < length ? length - position : 0u;
                        if (count > 1048576) site.error(7, "JSON stream limit");
                        const auto buffer = bytes_.create(static_cast<int32_t>(count));
                        const auto read = memory_streams_.invoke(bytes_, arg.bits, Stream::Read, buffer, 0, count);
                        for (uint32_t i = 0; i < read; ++i) data += static_cast<char>(bytes_.read(buffer, i));
                        if (data.compare(0, 3, "\xef\xbb\xbf") == 0) data.erase(0, 3);
                    } catch (const io_record::BadArgument& error) {
                        throw Error{error.type};
                    }
                } else site.error(3, "invalid JSON deserializer input");
                const auto settings = json_documents_.snapshot({cfg.depth, cfg.trailing, cfg.duplicates, cfg.comments});
                id = json_documents_.parse(std::move(data), settings, true);
            }
            const auto& item = json_documents_.get(id);
            const auto kind = item.kind();
            if (tag == 14 || tag == 3) {
                if (tag == 14 && kind == 7) return {0, Kind::String};
                if (kind != 3) malformed();
                const auto decoded = json_dom::utf16(item.string());
                if (tag == 14) return {strings_.create(decoded), Kind::String};
                if (decoded.size() != 1) malformed();
                return {decoded[0]};
            }
            uint64_t bits = 0;
            if (tag == 2) {
                if (kind != 5 && kind != 6) malformed();
                bits = kind == 5;
            } else {
                std::string_view raw;
                if (kind == 4) raw = json_documents_.raw(item);
                else if (kind == 3 && (cfg.number & 5u)) {
                    raw = item.string();
                    if (!(cfg.number & 1u) && !(tag >= 12 && json_ser::special(json_dom::utf16(raw)))) malformed();
                    if (raw.empty()) malformed();
                    if (raw.front() == '+' && tag < 12) {
                        if ((tag & 1u) || raw.size() < 2 || raw[1] < '0' || raw[1] > '9') malformed();
                        raw.remove_prefix(1);
                    }
                    if (tag >= 12 && raw.find_first_of(" \r\n\t,") != std::string_view::npos) malformed();
                } else malformed();
                if (tag == 12 || tag == 13) {
                    try {
                        return Value::from(scalar_parse(json_dom::utf16(raw), 167, tag));
                    } catch (const StorageError& error) {
                        if (error.status != 6) throw;
                        malformed();
                    }
                }
                if (raw.empty() || !json_dom::parse_integer(raw, tag, bits)) malformed();
            }
            if (boxed) {
                const auto kind_tag = tag == 8 ? Kind::I32 : Kind::Boolean;
                return {storage_.box(interp::signed_bits(static_cast<uint32_t>(bits)), kind_tag), Kind::Object};
            }
            if (tag == 10 || tag == 11) return Value::from({Kind::I64, bits});
            return {static_cast<uint32_t>(bits)};
        } catch (const io_record::BadArgument& error) {
            const auto id = exception_id(error.type, site);
            if (!error.name.empty()) exception_types_.at(id - 1).parameter = strings_.create(error.name);
            throw Raised{{6, site.token, site.il, error.type}, id};
        } catch (const json_dom::Error& error) {
            const auto id = exception_id(error.type, site);
            if (error.parameter) exception_types_.at(id - 1).parameter = strings_.create(error.parameter);
            throw Raised{{6, site.token, site.il, error.type}, id};
        }
