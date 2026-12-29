        case Builtin::JsonDocument: try {
            using Op = json_dom::Op;
            using Token = json_dom::Token;
            const auto op = static_cast<Op>(call.id & 255u);
            auto& pool = json_documents_;
            const auto input = [&](const Value& source, const char16_t* param) -> std::string {
                if (source.kind == Kind::String || source.kind == Kind::Null) {
                    if (!source.bits) throw json_dom::Error{"System.ArgumentNullException", param};
                    return json_dom::utf8(strings_.text(source.bits));
                }
                if (source.count > 1048576) site.error(7, "JSON document input limit");
                if (source.kind == Kind::CharSpan || source.kind == Kind::ReadOnlyCharSpan ||
                    source.kind == Kind::ReadOnlyCharMemory || source.kind == Kind::CharMemory)
                    return json_dom::utf8(chars_.view(source.bits, source.index, source.count, strings_));
                if (source.frame || source.stack_backed) site.error(5, "JSON byte input requires managed storage");
                std::string result(source.count, 0);
                for (uint32_t j = 0; j < source.count; ++j)
                    result[j] = static_cast<char>(bytes_.read(source.bits, source.index + j));
                return result;
            };
            const auto managed = [&](std::string_view text) -> Value {
                return {strings_.create(json_dom::utf16(text)), Kind::String};
            };
            if (op == Op::DeepEquals) return Value::number(pool.equal(args[0].bits, args[1].bits));
            if (op == Op::Parse && call.signature.parameters.front() == io_record::stream_type) {
                using Stream = io_record::StreamOp;
                const auto stream = args.at(0).bits;
                if (!stream) throw json_dom::Error{"System.ArgumentNullException", u"utf8Json"};
                try {
                    const auto length = memory_streams_.invoke(bytes_, stream, Stream::Length, 0, 0, 0);
                    const auto position = memory_streams_.invoke(bytes_, stream, Stream::Position, 0, 0, 0);
                    const auto remaining = position < length ? length - position : 0u;
                    if (remaining > 1048576) site.error(7, "JSON stream input limit");
                    const auto id = bytes_.create(static_cast<int32_t>(remaining));
                    const auto count = memory_streams_.invoke(bytes_, stream, Stream::Read, id, 0, remaining);
                    std::string source(count, 0);
                    for (uint32_t j = 0; j < count; ++j) source[j] = static_cast<char>(bytes_.read(id, j));
                    if (source.compare(0, 3, "\xef\xbb\xbf") == 0) source.erase(0, 3);
                    return {pool.parse(std::move(source), args[1].bits, false), Kind::JsonDoc};
                } catch (const io_record::BadArgument& failure) {
                    throw json_dom::Error{failure.type};
                }
            }
            if (op == Op::Parse) {
                const auto result = call.signature.result.kind;
                return {pool.parse(input(args.at(0), u"json"), args.at(1).bits, result == Kind::JsonElement), result};
            }
            if (call.owner == json_dom::doc) {
                if (!receiver.bits) throw json_dom::Error{"System.NullReferenceException"};
                if (op == Op::Dispose) {
                    pool.dispose(receiver.bits);
                    return {};
                }
                return {receiver.bits, Kind::JsonElement};
            }
            const auto self = slot(receiver, site).bits;
            if (call.owner == json_dom::options) {
                auto cfg = pool.setting(self);
                if (args.empty()) return {cfg.read(op)};
                cfg.set(op, args[0].bits);
                write(receiver, {pool.snapshot(cfg), Kind::JsonDocOptions}, site);
                return {};
            }
            if (call.owner == json_dom::elements || call.owner == json_dom::properties) {
                auto cursor = pool.state(self);
                if (op == Op::Dispose) {
                    cursor.offset = UINT32_MAX;
                    write(receiver, {pool.cursor(cursor), call.owner.kind}, site);
                    return {};
                }
                const auto size = cursor.parent ? static_cast<uint32_t>(pool.get(cursor.parent).children.size()) : 0;
                if (op == Op::Current) {
                    const auto current = cursor.offset && cursor.offset <= size ? pool.at(cursor.parent, cursor.offset - 1) : 0;
                    return {current, call.signature.result.kind};
                }
                if (op == Op::Rewind) return {pool.cursor({cursor.parent, 0}), call.owner.kind};
                if (op == Op::Move && cursor.offset <= size) ++cursor.offset;
                if (op == Op::Reset) cursor.offset = 0;
                write(receiver, {pool.cursor(cursor), call.owner.kind}, site);
                if (op == Op::Move) return Value::number(cursor.offset <= size);
                return {};
            }
            if (op == Op::Value) return {self, Kind::JsonElement};
            if (!self && op == Op::KindOf) return {};
            if (!self && op == Op::Text) return managed({});
            const auto& node = pool.get(self);
            const bool property = call.owner == json_dom::property;
            switch (op) {
            case Op::KindOf: return {node.kind()};
            case Op::Name: return managed(node.key());
            case Op::Text:
                if (property) return managed(pool.raw(node, true));
                if (node.token == Token::Null) return managed({});
                if (node.token == Token::True) return managed("True");
                if (node.token == Token::False) return managed("False");
                if (node.token == Token::String) return managed(node.string());
                return managed(pool.raw(node));
            case Op::Raw: return managed(pool.raw(node));
            case Op::Clone: return {pool.clone(self), Kind::JsonElement};
            case Op::String:
                if (node.token == Token::Null) return {0, Kind::String};
                return managed(node.string());
            case Op::Boolean:
                if (node.token != Token::True && node.token != Token::False) json_dom::invalid();
                return Value::number(node.token == Token::True);
            case Op::Equals: {
                const bool null = !args[0].bits && !args[0].count;
                if (!property && node.token == Token::Null) return Value::number(null);
                const auto& actual = property ? node.key() : node.string();
                return Value::number(null ? actual.empty() : actual == input(args[0], u"text"));
            }
            case Op::Item:
                node.require(Token::StartArray);
                return {pool.at(self, args[0].bits), Kind::JsonElement};
            case Op::ArrayLength: case Op::PropertyCount:
                node.require(op == Op::ArrayLength ? Token::StartArray : Token::StartObject);
                return {static_cast<uint32_t>(node.children.size())};
            case Op::Array: case Op::Object:
                node.require(op == Op::Array ? Token::StartArray : Token::StartObject);
                return {pool.cursor({self, 0}), call.signature.result.kind};
            case Op::GetProperty: case Op::TryProperty: {
                const auto found = pool.find(self, input(args[0], u"propertyName"));
                if (op == Op::TryProperty) {
                    write(args[1], {found, Kind::JsonElement}, site);
                    return Value::number(found != 0);
                }
                if (!found) throw json_dom::Error{"System.Collections.Generic.KeyNotFoundException"};
                return {found, Kind::JsonElement};
            }
            case Op::Date: {
                const auto type = args.empty() ? call.signature.result.kind :
                    call.signature.parameters.front().kind == Kind::DateTimeOffsetAddress ? Kind::DateTimeOffset : Kind::DateTime;
                Number parsed{};
                const bool ok = json_date(node.string(), type, parsed, offsets_);
                if (args.empty()) {
                    if (!ok) json_dom::format();
                    return Value::from(parsed);
                }
                write(args[0], Value::from(parsed), site);
                return Value::number(ok);
            }
            case Op::TryBinary: {
                const auto& encoded = node.string();
                try {
                    const auto data = json_dom::binary(encoded);
                    const auto buffer = bytes_.create(static_cast<int32_t>(data.size()));
                    for (uint32_t j = 0; j < data.size(); ++j) bytes_.write(buffer, j, data[j]);
                    slot(args[0], site) = {buffer, Kind::ByteArray};
                    return Value::number(1);
                } catch (const json_dom::Error& error) {
                    if (std::string_view(error.type) != "System.FormatException") throw;
                    slot(args[0], site) = {0, Kind::ByteArray};
                    return Value::number(0);
                }
            }
            case Op::Binary: {
                const auto data = json_dom::binary(node.string());
                const auto id = bytes_.create(static_cast<int32_t>(data.size()));
                for (uint32_t j = 0; j < data.size(); ++j) bytes_.write(id, j, data[j]);
                return {id, Kind::ByteArray};
            }
            case Op::Guid: case Op::TryGuid: {
                GuidValues::Guid guid;
                const auto units = json_dom::utf16(node.string());
                const bool ok = units.length() == 36 && GuidValues::Guid::try_parse_exact(units, u"D", guid);
                const Value value{ok ? guids_.add(guid) : 0, Kind::GuidValue};
                if (op == Op::TryGuid) {
                    write(args[0], value, site);
                    return Value::number(ok);
                }
                if (!ok) json_dom::format();
                return value;
            }
            case Op::Integer: case Op::TryInteger: {
                node.require(Token::Number);
                uint64_t bits = 0;
                const auto tag = call.id >> 8;
                const bool ok = json_dom::parse_integer(pool.raw(node), tag, bits);
                if (op == Op::TryInteger) {
                    if (tag < 10) write(args[0], {static_cast<uint32_t>(bits)}, site);
                    else slot(args[0], site) = Value::from({Kind::I64, bits});
                    return Value::number(ok);
                }
                if (!ok) json_dom::format();
                if (tag < 10) return {static_cast<uint32_t>(bits)};
                return Value::from({Kind::I64, bits});
            }
            case Op::Decimal: case Op::TryDecimal: case Op::Real: {
                node.require(Token::Number);
                const auto raw = json_dom::utf16(pool.raw(node));
                if (op == Op::Real) {
                    const bool single = call.signature.result.kind == Kind::F32 || (call.id >> 8) == 12;
                    const auto value = Value::from(scalar_parse(raw, 167, single ? 12 : 13));
                    if (args.empty()) return value;
                    slot(args[0], site) = value;
                    return Value::number(1);
                }
                Value value{0, Kind::Decimal};
                bool success = true;
                try {
                    value = Value::from(decimals_.parse(raw, 167));
                } catch (const StorageError& err) {
                    if (err.status != 6) throw;
                    if (op == Op::Decimal) json_dom::format();
                    success = false;
                }
                if (op == Op::Decimal) return value;
                write(args[0], value, site);
                return Value::number(success);
            }
            default: site.error(3, "invalid JSON document operation");
            }
        } catch (const json_dom::Error& error) {
            const auto id = exception_id(error.type, site);
            if (error.parameter) exception_types_.at(id - 1).parameter = strings_.create(error.parameter);
            throw Raised{{6, site.token, site.il, error.type}, id};
        }
