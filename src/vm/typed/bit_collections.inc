// Included in the interpreter. A BitVector32 is its raw 32 bits. Section
// holds two nonnegative Int16s, mask in the low half and offset in the high.
Value bit_vector(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
    using Op = BitCollectionOp;
    const auto op = static_cast<Op>(call.id);
    const auto arg = args.empty() ? 0u : args[0].bits;
    if (op == Op::Construct) return {arg, Kind::BitVector};
    if (op == Op::Mask) {
        if (arg == 0x80000000u) site.error(6, "System.InvalidOperationException");
        return {arg ? arg << 1 : 1u};
    }
    if (op == Op::Section) {
        const auto maximum = arg & 0xffffu;
        if (!maximum || maximum > 32767) site.error(6, "System.ArgumentOutOfRangeException");
        uint32_t mask = 1;
        while (mask < maximum) mask = mask * 2 + 1;
        uint32_t offset = 0;
        if (args.size() == 2) {
            offset = args[1].bits >> 16;
            for (auto prev = args[1].bits & 0xffffu; prev; prev >>= 1) ++offset;
        }
        if (offset >= 32) site.error(6, "System.InvalidOperationException");
        return {(offset << 16) | mask, Kind::BitSection};
    }
    if (op == Op::EqualOp || op == Op::UnequalOp) return Value::number((arg == args[1].bits) == (op == Op::EqualOp));
    const auto raw = call.signature.instance ? slot(receiver, site).bits : arg;
    const auto offset = (arg >> 16) & 31;
    const auto mask = (arg & 0xffffu) << offset;
    switch (op) {
    case Op::Data: return {raw};
    case Op::SectionMask: return {raw & 0xffffu};
    case Op::Offset: return {raw >> 16};
    case Op::Get: return Value::number((raw & arg) == arg);
    case Op::Set:
        slot(receiver, site) = {args[1].bits ? raw | arg : raw & ~arg, Kind::BitVector};
        return {};
    case Op::ReadSection: return {(raw & mask) >> offset};
    case Op::WriteSection:
        slot(receiver, site) = {(raw & ~mask) | ((args[1].bits << offset) & mask), Kind::BitVector};
        return {};
    case Op::Equal:
        if (args[0].kind == Kind::Object && storage_.boxed(arg, call.owner.kind))
            return Value::number(raw == static_cast<uint32_t>(storage_.unbox(arg, call.owner.kind)));
        return Value::number(args[0].kind == call.owner.kind && raw == arg);
    case Op::Hash: return {raw};
    case Op::Text: {
        std::u16string text;
        if (call.owner.kind == Kind::BitVector) {
            text = u"BitVector32{";
            for (uint32_t i = 32; i; --i) text += ((raw >> (i - 1)) & 1) ? u'1' : u'0';
        } else {
            const auto hex = [&](uint32_t n) {
                for (int i = 12; i >= 0; i -= 4)
                    if (!i || (n >> i)) text += u"0123456789abcdef"[(n >> i) & 15];
            };
            text = u"Section{0x";
            hex(raw & 0xffffu);
            text += u", 0x";
            hex(raw >> 16);
        }
        text += u'}';
        return {strings_.create(text), Kind::String};
    }
    default: site.error(3, "invalid BitVector32 operation");
    }
}

using BitElement = Storage::ObjectElement;
struct BitCollectionState {
    Kind kind;
    uint32_t root;
    uint32_t version = 0;
    uint32_t length = 0;
    std::vector<uint32_t> words;
    std::deque<BitElement> items;

    uint32_t size() const {
        return kind == Kind::PackedBits ? length : static_cast<uint32_t>(items.size());
    }
    uint32_t tail() const { return (length & 31) ? (1u << (length & 31)) - 1 : ~0u; }
    uint32_t bit(uint32_t i) const { return (words[i >> 5] >> (i & 31)) & 1; }
};
struct BitCollectionCursor {
    uint32_t root;
    uint32_t version;
    int32_t count;
    int32_t index = -1;
    BitElement current{};
};

static constexpr uint32_t bit_cursor_tag = 0x40000000u;
std::map<uint32_t, BitCollectionState> bit_states_;
std::vector<BitCollectionCursor> bit_cursors_;
uint32_t bit_allocated_ = 0;

void bit_roots(std::vector<gc::Ref>& roots) const {
    const auto keep = [&](BitElement item) {
        if (item.bits && (item.kind == Kind::Object || item.kind == Kind::Array)) roots.push_back(item.bits);
    };
    for (const auto& state : bit_states_) {
        roots.push_back(state.first);
        for (auto item : state.second.items) keep(item);
    }
    for (const auto& cursor : bit_cursors_) keep(cursor.current);
}

void bit_budget(uint32_t count, Location site) {
    if (count > (1u << 20) - bit_allocated_) site.error(7, "collection allocation budget exhausted");
    bit_allocated_ += count;
}

BitElement bit_item(const BitCollectionState& state, uint32_t index) {
    if (state.kind == Kind::PackedBits) return {storage_.box(state.bit(index), Kind::Boolean), Kind::Object};
    return state.items[index];
}

Value bit_step(ArrayOp op, uint32_t id, Location site) {
    auto& cursor = bit_cursors_.at((id ^ bit_cursor_tag) - 1);
    auto& state = bit_states_.at(cursor.root);
    if (op == ArrayOp::Current) {
        if (cursor.index < 0 || cursor.index >= cursor.count) site.error(6, "System.InvalidOperationException");
        return {cursor.current.bits, cursor.current.kind};
    }
    if (cursor.version != state.version) site.error(6, "System.InvalidOperationException");
    if (op == ArrayOp::Reset) {
        cursor.index = -1;
        cursor.current = {};
        return {};
    }
    if (op != ArrayOp::MoveNext) site.error(3, "invalid collection enumerator operation");
    if (cursor.index < cursor.count) ++cursor.index;
    if (cursor.index == cursor.count) {
        cursor.current = {};
        return Value::number(0);
    }
    cursor.current = bit_item(state, static_cast<uint32_t>(cursor.index));
    return Value::number(1);
}

// The unused high bits are always zero. In particular shrinking then growing
// cannot reveal previously discarded data.
void bit_resize(BitCollectionState& state, uint32_t length, Location site) {
    if (length > (1u << 24)) site.error(7, "BitArray length budget exhausted");
    const auto count = (length + 31) / 32;
    if (count > state.words.size()) bit_budget(count - static_cast<uint32_t>(state.words.size()), site);
    state.length = length;
    state.words.resize(count);
    if (count) state.words.back() &= state.tail();
}

void bit_shift(BitCollectionState& state, uint32_t amount, bool left) {
    auto& words = state.words;
    if (amount >= state.length) {
        std::fill(words.begin(), words.end(), 0);
        return;
    }
    const auto size = static_cast<uint32_t>(words.size());
    const auto drop = amount / 32;
    const auto shift = amount & 31;
    // Walk away from the destination so neither source word is overwritten.
    for (uint32_t n = 0; n < size; ++n) {
        const auto dst = left ? size - n - 1 : n;
        const auto src = left ? dst - drop : dst + drop;
        const auto carry = left ? src - 1 : src + 1;
        uint32_t word = 0;
        if (src < size) word = left ? words[src] << shift : words[src] >> shift;
        if (shift && carry < size) word |= left ? words[carry] >> (32 - shift) : words[carry] << (32 - shift);
        words[dst] = word;
    }
    words.back() &= state.tail();
}

void bit_init(BitCollectionState& state, const std::vector<Value>& args, Location site) {
    const auto input = args.at(0);
    if (input.kind == Kind::I32) {
        if (input.integer() < 0) site.error(6, "System.ArgumentOutOfRangeException");
        bit_resize(state, input.bits, site);
        if (args.size() == 2 && args[1].bits && !state.words.empty()) {
            std::fill(state.words.begin(), state.words.end(), ~0u);
            state.words.back() &= state.tail();
        }
        return;
    }
    if (!input.bits) site.error(6, "System.ArgumentNullException");
    if (input.kind == Kind::Object) {
        const auto& source = bit_states_.at(input.bits);
        bit_resize(state, source.length, site);
        state.words = source.words;
        return;
    }
    const bool ints = input.kind == Kind::Array;
    const auto count = ints ? static_cast<uint32_t>(storage_.length(input.bits)) : bytes_.size(input.bits);
    const auto scale = ints ? 32u : input.kind == Kind::ByteArray ? 8u : 1u;
    if (count > 0x7fffffffu / scale) site.error(6, "System.ArgumentException");
    bit_resize(state, count * scale, site);
    for (uint32_t i = 0; i < count; ++i) {
        const auto value = ints ? static_cast<uint32_t>(storage_.element(input.bits, i)) :
            static_cast<uint32_t>(bytes_.read(input.bits, i));
        state.words[(i * scale) / 32] |= (scale == 1 ? (value != 0) : value) << ((i * scale) & 31);
    }
}

// Both sequences are stored in enumeration order. Inserting at the front
// reverses a constructor source exactly once for Stack(ICollection).
void bit_sequence_init(BitCollectionState& state, const std::vector<Value>& args, Location site) {
    if (args.empty()) return;
    const auto input = args.front();
    if (input.kind == Kind::I32) {
        if (input.integer() < 0) site.error(6, "System.ArgumentOutOfRangeException");
        if (args.size() == 2) {
            float factor;
            std::memcpy(&factor, &args[1].bits, sizeof(factor));
            if (!(factor >= 1 && factor <= 10)) site.error(6, "System.ArgumentOutOfRangeException");
        }
        if (input.bits > (1u << 20)) site.error(7, "collection capacity budget exhausted");
        return;
    }
    if (!input.bits) site.error(6, "System.ArgumentNullException");
    const auto* source = input.kind == Kind::Object ? &bit_states_.at(bit_states_.at(input.bits).root) : nullptr;
    const auto count = source ? source->size() : input.kind == Kind::BooleanArray ?
        bytes_.size(input.bits) : static_cast<uint32_t>(storage_.length(input.bits));
    bit_budget(count, site);
    for (uint32_t i = 0; i < count; ++i) {
        BitElement elem{};
        if (source) elem = bit_item(*source, i);
        else if (input.kind == Kind::Array) elem = {storage_.box(storage_.element(input.bits, i)), Kind::Object};
        else if (input.kind == Kind::BooleanArray)
            elem = {storage_.box(bytes_.read(input.bits, i), Kind::Boolean), Kind::Object};
        else elem = storage_.object_element(input.bits, i);
        if (state.kind == Kind::BoxQueue) state.items.push_back(elem);
        else state.items.push_front(elem);
    }
}

void bit_copy(const BitCollectionState& state, Value dest, int32_t index, Location site) {
    if (!dest.bits) null_serialization_argument("array", site);
    if (index < 0) site.error(6, "System.ArgumentOutOfRangeException");
    const bool ints = dest.kind == Kind::Array;
    const bool objects = dest.kind == Kind::ObjectArray;
    const bool bytes = dest.kind == Kind::ByteArray;
    const bool packed = state.kind == Kind::PackedBits;
    // A System.Array argument can carry a matrix or a ValuePool ID. Never
    // index the Boolean/Byte store with an ID from a different store.
    if (!ints && !objects && !bytes && dest.kind != Kind::BooleanArray) {
        if (packed) site.error(6, "System.ArgumentException");
        site.error(5, "unsupported collection copy destination");
    }
    const auto offset = static_cast<uint32_t>(index);
    const auto size = ints || objects ? static_cast<uint32_t>(storage_.length(dest.bits)) : bytes_.size(dest.bits);
    const auto scale = !packed ? 1u : ints ? 32u : bytes ? 8u : 1u;
    const auto count = (state.size() + scale - 1) / scale;
    if (offset > size || count > size - offset || (packed && objects)) site.error(6, "System.ArgumentException");
    for (uint32_t i = 0; i < count; ++i) {
        const auto dst = offset + i;
        if (packed) {
            if (ints) storage_.set_element(dest.bits, dst, interp::signed_bits(state.words[i]));
            else if (bytes) bytes_.write(dest.bits, dst, static_cast<uint8_t>(state.words[i / 4] >> ((i & 3) * 8)));
            else bytes_.write(dest.bits, dst, static_cast<uint8_t>(state.bit(i)));
        } else if (objects) {
            storage_.set_object_element(dest.bits, dst, state.items[i]);
        } else {
            const auto kind = ints ? Kind::I32 : bytes ? Kind::U8 : Kind::Boolean;
            const auto item = state.items[i];
            if (!item.bits || item.kind != Kind::Object || !storage_.boxed(item.bits, kind))
                site.error(6, "System.InvalidCastException");
            const auto scalar = storage_.unbox(item.bits, kind);
            if (ints) storage_.set_element(dest.bits, dst, scalar);
            else bytes_.write(dest.bits, dst, static_cast<uint8_t>(scalar));
        }
    }
}

Value bit_packed(BitCollectionOp op, BitCollectionState& state, Value receiver,
                 const std::vector<Value>& args, Location site) {
    using Op = BitCollectionOp;
    const auto arg = args.empty() ? 0u : args.front().bits;
    auto& words = state.words;
    switch (op) {
    case Op::Get: case Op::Set: {
        if (arg >= state.length) site.error(6, "System.ArgumentOutOfRangeException");
        if (op == Op::Get) return {state.bit(arg)};
        const auto mask = 1u << (arg & 31);
        if (args[1].bits) words[arg / 32] |= mask;
        else words[arg / 32] &= ~mask;
        break;
    }
    case Op::ReadOnly: return Value::number(0);
    case Op::All: case Op::Any:
        for (size_t i = 0; i < words.size(); ++i) {
            if (op == Op::Any && words[i]) return Value::number(1);
            const auto limit = i + 1 == words.size() ? state.tail() : ~0u;
            if (op == Op::All && words[i] != limit) return Value::number(0);
        }
        return Value::number(op == Op::All);
    case Op::Resize: case Op::Left: case Op::Right:
        if (args[0].integer() < 0) site.error(6, "System.ArgumentOutOfRangeException");
        if (op == Op::Resize) bit_resize(state, arg, site);
        else bit_shift(state, arg, op == Op::Left);
        break;
    case Op::Fill: std::fill(words.begin(), words.end(), arg ? ~0u : 0u); break;
    case Op::Not: for (auto& word : words) word = ~word; break;
    case Op::And: case Op::Or: case Op::Xor: {
        if (!arg) site.error(6, "System.ArgumentNullException");
        const auto& other = bit_states_.at(arg);
        if (other.length != state.length) site.error(6, "System.ArgumentException");
        for (size_t i = 0; i < words.size(); ++i) {
            if (op == Op::And) words[i] &= other.words[i];
            else if (op == Op::Or) words[i] |= other.words[i];
            else words[i] ^= other.words[i];
        }
        break;
    }
    default: site.error(3, "invalid BitArray operation");
    }
    if (!words.empty()) words.back() &= state.tail();
    ++state.version;
    return receiver;
}

Value bit_call(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
    using Op = BitCollectionOp;
    const auto op = static_cast<Op>(call.id);
    const auto owner = call.owner.kind;
    if (owner == Kind::BitVector || owner == Kind::BitSection) return bit_vector(call, receiver, args, site);
    const auto create = [&](BitCollectionState data) -> Value {
        if (bit_states_.size() >= 4096) site.error(7, "collection count budget exhausted");
        const auto id = storage_.object(0);
        if (!data.root) data.root = id;
        data.kind = owner;
        bit_states_.emplace(id, std::move(data));
        return {id, Kind::Object};
    };
    if (op == Op::Construct) {
        BitCollectionState data{};
        data.kind = owner;
        if (owner == Kind::PackedBits) bit_init(data, args, site);
        else bit_sequence_init(data, args, site);
        return create(std::move(data));
    }
    if (op == Op::Wrap) {
        if (!args[0].bits) site.error(6, "System.ArgumentNullException");
        BitCollectionState view{};
        view.root = bit_states_.at(args[0].bits).root;
        return create(std::move(view));
    }
    site.nonnull(receiver);
    auto& state = bit_states_.at(bit_states_.at(receiver.bits).root);
    const bool synchronized = state.root != receiver.bits;
    switch (op) {
    case Op::Length: return {state.size()};
    case Op::Sync: return Value::number(synchronized);
    case Op::SyncRoot: return {state.root, Kind::Object};
    case Op::Copy: bit_copy(state, args[0], args[1].integer(), site); return {};
    case Op::Clone: {
        bit_budget(static_cast<uint32_t>(state.words.size() + state.items.size()), site);
        auto copy = state;
        copy.root = 0;
        const auto value = create(std::move(copy));
        if (!synchronized) return value;
        BitCollectionState view{};
        view.root = value.bits;
        return create(std::move(view));
    }
    case Op::Cursor:
        if (bit_cursors_.size() >= 65536) site.error(7, "collection enumerator budget exhausted");
        bit_cursors_.push_back({state.root, state.version, static_cast<int32_t>(state.size())});
        return {bit_cursor_tag | static_cast<uint32_t>(bit_cursors_.size()), Kind::ArrayEnumerator};
    case Op::Clear: case Op::Trim:
        if (op == Op::Clear) state.items.clear();
        ++state.version;
        return {};
    case Op::Contains:
        for (const auto item : state.items)
            if (object_equal({item.bits, item.kind}, args[0], false)) return Value::number(1);
        return Value::number(0);
    case Op::Insert: {
        bit_budget(1, site);
        const BitElement item{args[0].bits, args[0].kind};
        if (owner == Kind::BoxQueue) state.items.push_back(item);
        else state.items.push_front(item);
        ++state.version;
        return {};
    }
    case Op::Peek: case Op::Remove: {
        if (state.items.empty()) site.error(6, "System.InvalidOperationException");
        const auto item = state.items.front();
        if (op == Op::Remove) {
            state.items.pop_front();
            ++state.version;
        }
        return {item.bits, item.kind};
    }
    case Op::Snapshot: {
        auto array = new_object_array(static_cast<int32_t>(state.size()), site);
        bit_copy(state, array, 0, site);
        return array;
    }
    default: return bit_packed(op, state, receiver, args, site);
    }
}
