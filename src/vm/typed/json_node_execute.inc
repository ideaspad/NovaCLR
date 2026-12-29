        case Builtin::JsonNode: try {
            using Op = json_tree::Op;
            using json_tree::Text;
            using json_dom::Error;
            using json_dom::invalid;
            auto& pool = json_nodes_;
            const auto op = static_cast<Op>(call.id & 255u);
            const auto tag = static_cast<uint8_t>(call.id >> 8);
            const auto node = [](uint32_t id) -> Value { return {id, Kind::JsonNode}; };
            const auto text = [&](const Text& str) -> Value { return {strings_.create(str), Kind::String}; };
            const auto key = [&](size_t index) -> Text {
                if (!args.at(index).bits) throw Error{"System.ArgumentNullException", u"propertyName"};
                return strings_.text(args[index].bits);
            };
            if (op == Op::Construct)
                return node(pool.make(call.owner == json_tree::object ? 1 : 2, args.at(0).bits));
            if (op == Op::Settings) {
                if (args.empty()) return {slot(receiver, site).bits};
                write(receiver, {args[0].bits ? 1u : 0u, Kind::JsonNodeSettings}, site);
                return {};
            }
            if (op == Op::Wrap) {
                const Value wrapped{1 + args.at(0).bits, Kind::NullableJsonSettings};
                if (receiver.kind == Kind::NullableJsonSettingsAddress) write(receiver, wrapped, site);
                return wrapped;
            }
            if (op == Op::Has || op == Op::Unwrap) {
                const auto bits = slot(receiver, site).bits;
                if (op == Op::Has) return Value::number(bits != 0);
                if (!bits) invalid();
                return {bits - 1, Kind::JsonNodeSettings};
            }
            if (op == Op::Parse || op == Op::FromElement) {
                const auto& arg = args.at(0);
                auto source = arg.bits;
                if (op == Op::Parse) {
                    std::string bytes;
                    if (call.signature.parameters.front().kind == Kind::String) {
                        if (!source) throw Error{"System.ArgumentNullException", u"json"};
                        bytes = json_dom::utf8(strings_.text(source));
                    } else if (call.signature.parameters.front() == io_record::stream_type) {
                        if (!source) throw Error{"System.ArgumentNullException", u"utf8Json"};
                        using Stream = io_record::StreamOp;
                        try {
                            const auto length = memory_streams_.invoke(bytes_, source, Stream::Length, 0, 0, 0);
                            const auto position = memory_streams_.invoke(bytes_, source, Stream::Position, 0, 0, 0);
                            const auto count = position < length ? length - position : 0u;
                            if (count > 1048576) site.error(7, "JSON stream limit");
                            const auto buffer = bytes_.create(static_cast<int32_t>(count));
                            const auto read = memory_streams_.invoke(bytes_, source, Stream::Read, buffer, 0, count);
                            for (uint32_t i = 0; i < read; ++i) bytes += static_cast<char>(bytes_.read(buffer, i));
                            if (bytes.compare(0, 3, "\xef\xbb\xbf") == 0) bytes.erase(0, 3);
                        } catch (const io_record::BadArgument& error) {
                            throw Error{error.type};
                        }
                    } else {
                        if (arg.frame || arg.stack_backed) site.error(5, "JSON node requires managed byte input");
                        if (arg.count > 1048576) site.error(7, "JSON node input limit");
                        for (uint32_t i = 0; i < arg.count; ++i) bytes += static_cast<char>(bytes_.read(arg.bits, arg.index + i));
                    }
                    source = json_documents_.parse(std::move(bytes), args.at(2).bits, true);
                }
                const auto kind = json_documents_.get(source).kind();
                const auto result = call.signature.result;
                if (kind != 7 && ((result == json_tree::array && kind != 2) || (result == json_tree::object && kind != 1) ||
                                  (result == json_tree::value && kind < 3))) invalid();
                return node(pool.convert(json_documents_, source, args[1].bits));
            }
            const auto create = [&](uint32_t options) -> uint32_t {
                const auto& arg = args.at(0);
                const bool nullable = arg.kind == Kind::NullableInt || arg.kind == Kind::NullableBool;
                if (nullable && !arg.high) return 0;
                const auto bits = nullable ? arg.bits : arg.numeric().bits;
                if (tag == 14 && !arg.bits) return 0;
                Text str;
                uint32_t kind = 4;
                if (tag == 2) {
                    str = arg.bits ? u"true" : u"false";
                    kind = arg.bits ? 5 : 6;
                } else if (tag == 3) {
                    str += static_cast<char16_t>(arg.bits);
                    kind = 3;
                } else if (tag == 14) {
                    str = strings_.text(arg.bits);
                    kind = 3;
                } else if (tag == 15) str = decimals_.format(arg.bits);
                else if (tag == 16) {
                    char16_t buffer[36]{};
                    size_t count = 0;
                    guids_.get(arg.bits).try_format({}, buffer, 36, count);
                    str.assign(buffer, count);
                    kind = 3;
                } else if (tag == 17 || tag == 18) {
                    str = date_output(arg.numeric(), u"O", offsets_);
                    if (str.size() >= 27 && str[19] == '.') {
                        size_t pos = 27;
                        while (pos > 20 && str[pos - 1] == '0') --pos;
                        if (pos == 20) --pos;
                        str.erase(pos, 27 - pos);
                    }
                    kind = 3;
                } else str = builder_scalar(tag, bits);
                return pool.make(kind, options, std::move(str), tag, bits);
            };
            if (op == Op::Create) return node(create(args.size() > 1 ? args[1].bits : 0));
            if (op == Op::Equal) {
                if (!args[0].bits || !args[1].bits) return Value::number(args[0].bits == args[1].bits);
                const auto parse = [&](uint32_t id) {
                    pool.check(json_documents_, id, false);
                    return json_documents_.parse(json_dom::utf8(pool.serialize(id)), 0, true);
                };
                const auto a = parse(args[0].bits);
                const auto b = parse(args[1].bits);
                return Value::number(json_documents_.equal(a, b));
            }
            const auto id = call.signature.instance ? receiver.bits : args.at(0).bits;
            if (!id && op == Op::Read) {
                if (tag == 14) return {0, Kind::String};
                if (call.signature.result.kind == Kind::NullableInt || call.signature.result.kind == Kind::NullableBool)
                    return {0, call.signature.result.kind};
                throw Error{"System.NullReferenceException"};
            }
            const auto& item = pool.get(id);
            pool.check(json_documents_, id, op >= Op::GetIndex && op <= Op::AppendValue);
            const auto parent = item.parent;
            const auto count = item.count();
            const bool obj = item.kind == 1;
            switch (op) {
            case Op::Read: case Op::TryRead: {
                const auto read = [&]() -> Value {
                    if (item.scalar && item.scalar != tag) invalid();
                    if (tag == 14) {
                        if (item.kind != 3) invalid();
                        return text(item.text);
                    }
                    if (item.scalar) return Value::from({json_tree::scalar(tag).kind, item.bits});
                    if (tag == 2) {
                        if (item.kind != 5 && item.kind != 6) invalid();
                        return Value::number(item.kind == 5);
                    }
                    if (tag == 3) {
                        if (item.kind != 3 || item.text.size() != 1) invalid();
                        return {item.text.front()};
                    }
                    if (tag == 17 || tag == 18) {
                        if (item.kind != 3) invalid();
                        Number parsed{};
                        if (!json_date(json_dom::utf8(item.text), json_tree::scalar(tag).kind, parsed, offsets_)) json_dom::format();
                        return Value::from(parsed);
                    }
                    if (tag == 16) {
                        GuidValues::Guid guid;
                        if (item.kind != 3 || !GuidValues::Guid::try_parse_exact(item.text, u"D", guid)) invalid();
                        return {guids_.add(guid), Kind::GuidValue};
                    }
                    if (item.kind != 4) invalid();
                    if (tag == 15) return Value::from(decimals_.parse(item.text, 167));
                    if (tag == 12 || tag == 13) return Value::from(scalar_parse(item.text, 167, tag));
                    uint64_t bits = 0;
                    if (!json_dom::parse_integer(json_dom::utf8(item.text), tag, bits)) json_dom::format();
                    if (tag < 10) return {static_cast<uint32_t>(bits)};
                    return Value::from({Kind::I64, bits});
                };
                if (op == Op::Read) {
                    auto result = read();
                    if (call.signature.result.kind == Kind::NullableInt || call.signature.result.kind == Kind::NullableBool) {
                        result.kind = call.signature.result.kind;
                        result.high = 1;
                    }
                    return result;
                }
                try {
                    write(args[0], read(), site);
                    return Value::number(1);
                } catch (const Error&) {
                    write(args[0], {}, site);
                    return Value::number(0);
                }
            }
            case Op::AsObject: if (!obj) invalid(); return node(id);
            case Op::AsArray: if (item.kind != 2) invalid(); return node(id);
            case Op::AsValue: if (item.container()) invalid(); return node(id);
            case Op::Parent: return node(parent);
            case Op::Root: return node(pool.root(id));
            case Op::Options: return {pool.options(id), Kind::NullableJsonSettings};
            case Op::KindOf: return {item.kind};
            case Op::Path: return text(pool.path(id));
            case Op::Index:
                if (!parent || pool.get(parent).kind != 2) invalid();
                return {pool.index(parent, id)};
            case Op::Key:
                if (!parent || pool.get(parent).kind != 1) invalid();
                return text(pool.at(parent, pool.index(parent, id)).key);
            case Op::Clone: return node(pool.clone(id));
            case Op::Serialize: {
                const auto cfg = xml_settings_.json_config(args.at(0).bits, false);
                json_tree::Format format{cfg.indent, cfg.character, cfg.width, cfg.number};
                if (cfg.newline) format.newline = strings_.text(cfg.newline);
                return text(pool.serialize(id, format));
            }
            case Op::Display: return text(pool.display(id));
            case Op::Count: return {count};
            case Op::Clear: pool.remove(id, 0, count); return {};
            case Op::GetIndex: return node(pool.at(id, args[0].bits).id);
            case Op::SetIndex: {
                const auto pos = args[0].bits;
                pool.put(id, pos, pool.at(id, pos).key, args[1].bits, true);
                return {};
            }
            case Op::RemoveAt: pool.remove(id, args[0].bits); return {};
            case Op::RemoveRange: {
                const auto index = args[0].bits;
                const auto length = args[1].bits;
                if (index > INT32_MAX) throw Error{"System.ArgumentOutOfRangeException", u"index"};
                if (length > INT32_MAX) throw Error{"System.ArgumentOutOfRangeException", u"count"};
                if (index > count || length > count - index) throw Error{"System.ArgumentException"};
                pool.remove(id, index, length);
                return {};
            }
            case Op::Insert: case Op::SetName:
                pool.put(id, args[0].bits, obj ? key(1) : Text{}, args.back().bits, op == Op::SetName);
                return {};
            case Op::Add: case Op::AppendValue:
                pool.put(id, count, obj ? key(0) : Text{}, op == Op::Add ? args.back().bits : create(0), false);
                return {};
            case Op::Replace: {
                if (!parent) return {};
                const auto pos = pool.index(parent, id);
                pool.put(parent, pos, pool.at(parent, pos).key, tag ? create(0) : args.at(0).bits, true);
                return {};
            }
            case Op::GetKey: case Op::SetKey: case Op::IndexOf: case Op::Remove: case Op::Contains:
            case Op::TryAdd: case Op::TryGet: {
                if (!obj && (op == Op::GetKey || op == Op::SetKey)) invalid();
                const auto name = obj ? key(0) : Text{};
                const auto pos = obj ? pool.find(id, name) : pool.index(id, args[0].bits);
                const bool found = pos != UINT32_MAX;
                if (op == Op::GetKey) return node(found ? pool.at(id, pos).id : 0);
                if (op == Op::IndexOf) return {pos};
                if (op == Op::Contains) return Value::number(found);
                if (op == Op::Remove) {
                    if (found) pool.remove(id, pos);
                    return Value::number(found);
                }
                if (op == Op::TryGet) {
                    slot(args[1], site) = node(found ? pool.at(id, pos).id : 0);
                    if (args.size() == 3) write(args[2], {pos}, site);
                    return Value::number(found);
                }
                if (!found || op == Op::SetKey)
                    pool.put(id, found ? pos : count, found ? pool.at(id, pos).key : name, args[1].bits, found);
                if (args.size() == 3) write(args[2], {found ? pos : count}, site);
                if (op == Op::TryAdd) return Value::number(!found);
                return {};
            }
            default: site.error(3, "invalid JSON node operation");
            }
        } catch (const json_dom::Error& error) {
            const auto id = exception_id(error.type, site);
            if (error.parameter) exception_types_.at(id - 1).parameter = strings_.create(error.parameter);
            throw Raised{{6, site.token, site.il, error.type}, id};
        }
