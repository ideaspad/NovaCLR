// State is scoped to this managed execution. Exception identities and strings
// remain local handles and are never process-wide VB globals.
basic_runtime::ErrorState vb_error_;
std::map<uint32_t, uint32_t> vb_created_;
uint32_t vb_empty_ = 0;
uint32_t vb_seed_ = 0x50000;

struct VbMessage {
    uint32_t number;
    const char* reason;
    const char16_t* text;
};

static VbMessage vb_message(uint32_t code) {
    static constexpr VbMessage table[] = {
        #include "basic_messages.inc"
    };
    for (const auto& item : table)
        if (item.number == code) return item;
    return {code, "System.Exception", nullptr};
}

static uint32_t vb_number(std::string_view type) {
    if (type == "System.OverflowException") return 6;
    if (type == "System.OutOfMemoryException") return 7;
    if (type == "System.IndexOutOfRangeException") return 9;
    if (type == "System.DivideByZeroException") return 11;
    if (type == "System.InvalidCastException" || type == "System.FormatException" ||
        type == "System.NotSupportedException") return 13;
    if (type == "System.StackOverflowException") return 28;
    if (type == "System.IO.FileNotFoundException") return 53;
    if (type == "System.IO.EndOfStreamException") return 62;
    if (type == "System.IO.DirectoryNotFoundException") return 76;
    if (type == "System.NullReferenceException") return 91;
    if (type == "System.MissingMemberException") return 438;
    return 5;
}

void vb_clear() {
    vb_error_ = {};
    if (!vb_empty_) vb_empty_ = strings_.create(u"");
    vb_error_.source = vb_error_.description = vb_error_.help = vb_empty_;
}

Value vb_error(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
    using Action = basic_runtime::Op;
    const auto op = static_cast<Action>(call.id);
    if (call.signature.instance) site.nonnull(receiver);
    if (!vb_empty_) vb_clear();
    auto& state = vb_error_;
    const auto number = [&](uint32_t code) {
        if ((code & 0xffff0000u) == 0x800a0000u) return code & 0xffffu;
        if (interp::signed_bits(code) > 65535) site.error(6, "System.FormatException");
        return code;
    };
    const auto text = [&](uint32_t& id) {
        if (args.empty()) return Value{id, Kind::String};
        id = args[0].bits;
        return Value{};
    };
    switch (op) {
    case Action::Error: return {1, Kind::BasicError};
    case Action::Line: return {state.line};
    case Action::Clear: vb_clear(); return {};
    case Action::Get: return {state.exception, Kind::Exception};
    case Action::Number:
        if (args.empty()) return {state.number};
        state.number = number(args[0].bits);
        return {};
    case Action::HelpContext:
        if (args.empty()) return {state.context};
        state.context = args[0].bits;
        return {};
    case Action::Description: return text(state.description);
    case Action::Source: return text(state.source);
    case Action::Help: return text(state.help);
    case Action::Set: {
        const auto id = args.at(0).bits;
        if (!id) { vb_clear(); return {}; }
        const auto& error = exception_types_.at(id - 1);
        if (state.pending != id) {
            vb_clear();
            const auto created = vb_created_.find(id);
            state.number = created == vb_created_.end() ? vb_number(error.reason) : created->second;
            state.source = error.source;
            state.description = error.message;
            if (!state.description) {
                const auto* message = default_exception_message(error.reason, error.arity);
                if (!message) site.error(5, "unsupported VB exception message");
                const std::string_view view(message);
                state.description = strings_.create(std::u16string(view.begin(), view.end()));
            }
        }
        state.pending = 0;
        state.exception = id;
        state.line = args.size() > 1 ? args[1].bits : 0;
        return {};
    }
    case Action::Message: {
        if (args.empty()) return {state.description, Kind::String};
        if (args[0].integer() >= 65535) site.error(6, "System.ArgumentException");
        const auto code = number(args[0].bits);
        if (!code) return {vb_empty_, Kind::String};
        if (interp::signed_bits(code) < 0)
            return {strings_.create(u"Application-defined or object-defined error."), Kind::String};
        const auto item = vb_message(code);
        return {item.text ? strings_.create(item.text) : 0, Kind::String};
    }
    case Action::Raise: case Action::Create: {
        const auto code = number(args.at(0).bits);
        if (!code) site.error(6, "System.ArgumentException");
        const auto item = vb_message(code);
        vb_clear();
        state.number = code;
        auto message = item.text ? strings_.create(item.text) : 0u;
        if (op == Action::Raise) {
            const auto coerce = [&](size_t index, uint8_t tag) {
                const auto arg = args.at(index).numeric();
                return static_cast<uint32_t>(basic_runtime::convert(storage_, strings_, bytes_, chars_,
                    decimals_, arg, tag, false).bits);
            };
            const auto& name = plan_.image->assembly_name;
            state.source = args[1].bits ? coerce(1, 14) : strings_.create(std::u16string(name.begin(), name.end()));
            if (args[2].bits) message = coerce(2, 14);
            state.description = message;
            if (args[3].bits) state.help = coerce(3, 14);
            if (args[4].bits) state.context = coerce(4, 8);
        }
        const auto id = exception_id(item.reason, site);
        auto& error = exception_types_.at(id - 1);
        error.message = message;
        error.original = message;
        vb_created_.emplace(id, code);
        if (op == Action::Create) return {id, Kind::Exception};
        error.source = state.source;
        state.pending = id;
        throw Raised{{6, site.token, site.il, item.reason}, id};
    }
    default: site.error(3, "invalid VB error service");
    }
}

#include "basic_loops.inc"

Value basic_services(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
    if (call.builtin == Builtin::BasicError) return vb_error(call, receiver, args, site);
    using Action = basic_runtime::Op;
    const auto op = static_cast<Action>(call.id & 255);
    switch (op) {
    case Action::LoopInit: case Action::LoopNext: return vb_loop(op, args, site);
    case Action::CopyArray: {
        const auto source = args[0].bits;
        const auto destination = args[1].bits;
        if (source && storage_.length(source)) {
            const auto count = std::min(storage_.length(source), storage_.length(destination));
            if (source != destination)
                for (int32_t i = 0; i < count; ++i)
                    storage_.set_element(destination, i, storage_.element(source, i));
        }
        return args[1];
    }
    case Action::Generic: case Action::Change: {
        auto tag = static_cast<uint8_t>(call.id >> 8);
        if (op == Action::Change) {
            const auto id = args.at(1).bits;
            if (!id) site.error(6, "System.ArgumentException");
            const auto it = plan_.types.find(id);
            if (it == plan_.types.end() && id > UINT16_MAX) site.error(5, "unsupported VB target type");
            const auto type = it == plan_.types.end() ? static_cast<Kind>(id) : it->second.kind;
            if (it != plan_.types.end() && it->second.token) site.error(5, "unsupported VB target type");
            constexpr Kind primitive[] = {
                Kind::Void, Kind::Void, Kind::Boolean, Kind::Character, Kind::I8, Kind::U8, Kind::I16,
                Kind::U16, Kind::I32, Kind::U32, Kind::I64, Kind::U64, Kind::F32, Kind::F64, Kind::String
            };
            if (type == Kind::Object) tag = 28;
            for (uint8_t i = 2; i < std::size(primitive); ++i)
                if (type == primitive[i]) tag = i;
            if (!tag) site.error(5, "unsupported VB target type");
        }
        return Value::from(basic_runtime::convert(storage_, strings_, bytes_, chars_, decimals_,
                                                 args[0].numeric(), tag, op == Action::Change));
    }
    case Action::Sync: {
        const auto arg = args.at(0);
        if (!arg.bits || arg.kind == Kind::String || arg.kind == Kind::Array) return {};
        if (arg.kind == Kind::Object && !boxed_dates_.count(arg.bits)) {
            for (auto kind : {Kind::Boolean, Kind::Character, Kind::I8, Kind::U8, Kind::I16, Kind::U16,
                              Kind::I32, Kind::U32, Kind::I64, Kind::U64, Kind::F32, Kind::F64, Kind::TimeSpan,
                              Kind::GuidValue, Kind::Rune})
                if (storage_.boxed(arg.bits, kind)) site.error(6, "System.ArgumentException");
            return {};
        }
        if (arg.kind == Kind::BoxedStruct || arg.kind == Kind::BoxedDecimal || arg.kind == Kind::Object)
            site.error(6, "System.ArgumentException");
        site.error(5, "unsupported VB lock operand");
    }
    case Action::Mid: {
        auto& destination = slot(args[0], site);
        const auto start = args[1].integer();
        const auto length = args[2].integer();
        if (!destination.bits || start < 1 || length < 0) site.error(6, "System.ArgumentException");
        auto buffer = strings_.text(destination.bits);
        const auto offset = static_cast<size_t>(start - 1);
        if (offset >= buffer.size()) site.error(6, "System.ArgumentException");
        if (!args[3].bits || !length) return {};
        const auto& replacement = strings_.text(args[3].bits);
        const auto count = std::min({buffer.size() - offset, replacement.size(), static_cast<size_t>(length)});
        buffer.replace(offset, count, replacement, 0, count);
        destination = {strings_.create(buffer), Kind::String};
        return {};
    }
    case Action::NextFloat: case Action::NextDouble: {
        const auto read_number = [&](size_t index) {
            const auto bits = args.at(index).numeric().bits;
            if (op == Action::NextFloat) {
                float value;
                const auto low = static_cast<uint32_t>(bits);
                std::memcpy(&value, &low, sizeof(value));
                return static_cast<double>(value);
            }
            double value;
            std::memcpy(&value, &bits, sizeof(value));
            return value;
        };
        const auto counter = read_number(0), until = read_number(1), step = read_number(2);
        return Value::number(step >= 0 ? counter <= until : counter >= until);
    }
    case Action::NextDecimal: case Action::Fix: case Action::Floor: {
        std::vector<Number> input;
        for (const auto& arg : args) input.push_back(arg.numeric());
        return Value::from(basic_runtime::decimal_operation(op, decimals_, input));
    }
    case Action::Randomize: {
        // VB combines the two upper words of the double with the low seed byte.
        const auto high = static_cast<uint32_t>(args.at(0).numeric().bits >> 32);
        vb_seed_ = (vb_seed_ & 255u) | (((high >> 16) ^ (high & 65535u)) << 8);
        return {};
    }
    case Action::Random: {
        const auto raw = args.empty() ? 0x3f800000u : args[0].bits;
        if (raw & 0x7fffffffu) {
            if (raw >> 31) vb_seed_ = (raw + (raw >> 24)) & 0xffffffu;
            vb_seed_ = (vb_seed_ * 0x43fd43fdu + 0xc39ec3u) & 0xffffffu;
        }
        const auto value = static_cast<float>(vb_seed_) / 16777216.0f;
        uint32_t bits;
        std::memcpy(&bits, &value, sizeof(bits));
        return {bits, Kind::F32};
    }
    default: site.error(3, "invalid VB runtime service");
    }
}
