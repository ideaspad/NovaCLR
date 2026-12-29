// A VB For loop keeps its converted limit and step in an execution-local
// token. The counter is supplied again by the caller on each iteration.
struct VbLoop {
    uint8_t tag;
    Number limit;
    Number step;
};
std::map<uint32_t, VbLoop> vb_loops_;

Value vb_loop(basic_runtime::Op op, const std::vector<Value>& args, Location site) {
    const bool init = op == basic_runtime::Op::LoopInit;
    const auto type = [&](Value input) -> uint8_t {
        if (!input.bits) site.error(6, init ? "System.ArgumentException" : "System.NullReferenceException");
        if (input.kind == Kind::String) return 14;
        if (input.kind != Kind::Object) site.error(5, "unsupported VB loop operand");
        constexpr Kind kinds[] = {Kind::Void, Kind::Void, Kind::Boolean, Kind::Character, Kind::I8,
            Kind::U8, Kind::I16, Kind::U16, Kind::I32, Kind::U32, Kind::I64, Kind::U64, Kind::F32, Kind::F64};
        for (uint8_t i = 2; i < std::size(kinds); ++i)
            if (storage_.boxed(input.bits, kinds[i])) return i;
        site.error(5, "unsupported VB loop box");
    };
    const auto cast = [&](Value input, uint8_t tag) {
        return basic_runtime::convert(storage_, strings_, bytes_, chars_, decimals_, input.numeric(), tag, false);
    };
    const auto boxed = [&](Number value) -> Value {
        if (value.kind == Kind::I32)
            return {storage_.box(interp::signed_bits(static_cast<uint32_t>(value.bits))), Kind::Object};
        return {storage_.box_i64(value.bits, value.kind), Kind::Object};
    };
    VbLoop loop{};
    Number counter{};
    if (init) {
        const auto start = type(args[1]), end = type(args[2]), step = type(args[3]);
        const auto widest = std::max({start, end, step});
        const auto narrowest = std::min({start, end, step});
        if (narrowest <= 3 || (widest == 14 && narrowest != 14))
            site.error(6, "System.ArgumentException");
        if (widest < 8 || widest == 11 || widest == 9) site.error(5, "unsupported VB loop width");
        loop.tag = widest == 14 ? 13 : widest;
        counter = cast(args[1], loop.tag);
        loop.limit = cast(args[2], loop.tag);
        loop.step = cast(args[3], loop.tag);
        if (vb_loops_.size() >= 4096) site.error(7, "VB loop limit");
        const auto id = storage_.object(0);
        vb_loops_[id] = loop;
        slot(args[4], site) = {id, Kind::Object};
    } else {
        if (!args[1].bits) site.error(6, "System.Exception");
        const auto it = vb_loops_.find(args[1].bits);
        if (args[1].kind != Kind::Object || it == vb_loops_.end()) site.error(6, "System.InvalidCastException");
        loop = it->second;
        if (type(args[0]) != loop.tag) site.error(5, "unsupported VB counter type change");
        counter = cast(args[0], loop.tag);
        if (loop.tag == 8) {
            const auto a = interp::signed_bits(static_cast<uint32_t>(counter.bits));
            const auto b = interp::signed_bits(static_cast<uint32_t>(loop.step.bits));
            const auto sum = static_cast<int64_t>(a) + b;
            if (sum > INT32_MAX || sum < INT32_MIN) {
                slot(args.back(), site) = boxed({Kind::I64, static_cast<uint64_t>(sum)});
                return Value::number(0);
            }
            counter.bits = static_cast<uint32_t>(sum);
        } else {
            try {
                counter = numeric_binary(loop.tag == 10 ? 0xd6 : 0x58, counter, loop.step);
            } catch (const StorageError& failure) {
                if (failure.status != 6 || loop.tag != 10) throw;
                site.error(5, "VB loop requires decimal widening");
            }
        }
    }
    slot(args.back(), site) = boxed(counter);
    const bool ascending = numeric_binary(0x2f, loop.step, {loop.step.kind, 0}).bits != 0;
    return Value::from(numeric_binary(ascending ? 0x31 : 0x2f, counter, loop.limit));
}
