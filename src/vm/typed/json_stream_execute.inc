        case Builtin::JsonReader: try {
            using Op = json_scan::Op;
            using json_dom::Error;
            const auto op = static_cast<Op>(call.id & 255u);
            auto& pool = json_readers_;
            if (op == Op::TryParse) {
                auto cursor = pool.state(slot(args[0], site).bits);
                const auto id = pool.parse(cursor, json_documents_, false, true);
                slot(args[1], site) = {id, Kind::JsonDoc};
                if (id) write(args[0], {pool.save(cursor), Kind::JsonReader}, site);
                return Value::number(id != 0);
            }
            if (op == Op::Parse) {
                auto state = pool.state(slot(args[0], site).bits);
                const auto result = call.signature.result.kind;
                auto id = pool.parse(state, json_documents_, result != Kind::JsonDoc);
                if (result == Kind::JsonNode)
                    id = json_nodes_.convert(json_documents_, id, args.at(1).bits);
                write(args[0], {pool.save(state), Kind::JsonReader}, site);
                return {id, result};
            }
            if (op == Op::Create || op == Op::State) {
                Value result{};
                if (op == Op::State) result = {pool.save({args.at(0).bits}), Kind::JsonState};
                else {
                    const auto& bytes = args.at(0);
                    const bool simple = args.size() == 2;
                    const auto prior = simple ? json_scan::Cursor{args[1].bits} : pool.state(args.at(2).bits);
                    const auto id = pool.begin(prior, bytes.bits, bytes.index, json_reader_input(bytes, site),
                                               simple || args[1].bits != 0);
                    result = {id, Kind::JsonReader};
                }
                if (receiver.kind == Kind::JsonReaderAddress || receiver.kind == Kind::JsonStateAddress)
                    write(receiver, result, site);
                return result;
            }
            const auto self = slot(receiver, site).bits;
            if (call.owner == json_scan::options) {
                auto cfg = pool.settings(self);
                if (args.empty()) return {cfg.read(op)};
                cfg.set(op, args[0].bits);
                write(receiver, {pool.snapshot(cfg), Kind::JsonReadSettings}, site);
                return {};
            }
            auto state = pool.state(self);
            if (op == Op::Options) return {state.settings, Kind::JsonReadSettings};
            const auto& block = pool.block(state);
            const auto& token = pool.current(state);
            const auto raw_input = [&] { return std::string_view(block.input).substr(token.offset, token.length); };
            switch (op) {
            case Op::Read: return json_advance(receiver, site);
            case Op::CurrentState: return {self, Kind::JsonState};
            case Op::Final: return Value::number(block.final);
            case Op::Sequence: return Value::number(0);
            case Op::Escaped: return Value::number(state.value_escaped);
            case Op::Depth: return {token.depth};
            case Op::Token: return {token.kind};
            case Op::Consumed: return Value::from({Kind::I64, state.consumed});
            case Op::Start: return Value::from({Kind::I64, state.start});
            case Op::Span: return json_value_span(state, site);
            case Op::Equals: {
                const auto& compare = args.at(0);
                const auto& value = token.text();
                if (call.signature.parameters[0].kind == Kind::String)
                    return Value::number(compare.bits ? value == json_dom::utf8(strings_.text(compare.bits)) : value.empty());
                if (call.signature.parameters[0].kind == Kind::ReadOnlyCharSpan)
                    return Value::number(value == json_dom::utf8(chars_.view(compare.bits, compare.index, compare.count, strings_)));
                site.error(3, "invalid JSON text comparison binding");
            }
            case Op::Date: {
                token.require(7);
                const auto type = args.empty() ? call.signature.result.kind :
                    call.signature.parameters.front().kind == Kind::DateTimeOffsetAddress ? Kind::DateTimeOffset : Kind::DateTime;
                Number parsed{};
                const bool ok = json_date(token.text(), type, parsed, offsets_);
                if (args.empty()) {
                    if (!ok) json_dom::format();
                    return Value::from(parsed);
                }
                write(args[0], Value::from(parsed), site);
                return Value::number(ok);
            }
            case Op::TryBinary: {
                token.require(7);
                const auto& encoded = token.text();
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
                token.require(7);
                const auto data = json_dom::binary(token.text());
                const auto id = bytes_.create(static_cast<int32_t>(data.size()));
                for (uint32_t j = 0; j < data.size(); ++j) bytes_.write(id, j, data[j]);
                return {id, Kind::ByteArray};
            }
            case Op::Guid: case Op::TryGuid: {
                token.require(7);
                GuidValues::Guid guid;
                const auto units = json_dom::utf16(token.text());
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
                token.require(8);
                uint64_t bits = 0;
                const auto tag = call.id >> 8;
                const bool ok = json_dom::parse_integer(raw_input(), tag, bits);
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
                token.require(8);
                const auto raw = json_dom::utf16(raw_input());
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
            default: site.error(3, "invalid JSON reader operation");
            }
        } catch (const json_dom::Error& error) {
            const auto id = exception_id(error.type, site);
            if (error.parameter) exception_types_.at(id - 1).parameter = strings_.create(error.parameter);
            throw Raised{{6, site.token, site.il, error.type}, id};
        }
