// DictionaryEntry is a value. Each setter publishes a new descriptor,
// preserving earlier copies and boxed structs across explicit collections.
struct LegacyEntryData {
    LegacyElement key{};
    LegacyElement value{};
    uint32_t bucket = 0;
};

struct LegacyMapState {
    uint32_t family = 0;
    uint32_t root = 0;
    uint32_t version = 0;
    uint32_t keys = 0;
    uint32_t values = 0;
    uint32_t capacity = 0;
    uint32_t buckets = 0;
    float load = 0.72f;
    bool read_only = false;
    bool synchronized = false;
    bool ignore_case = false;
    std::vector<LegacyEntryData> entries;
};

struct LegacyMapIterator {
    uint32_t root;
    uint32_t version;
    int32_t position;
    LegacyEntryData current;
};

// ArrayList and BitArray occupy the two highest IEnumerator tag bits.
static constexpr uint32_t legacy_map_cursor_tag = 0x02000000u;
std::map<uint32_t, LegacyMapState> legacy_maps_;
std::map<uint32_t, LegacyEntryData> legacy_entry_boxes_;
std::vector<LegacyEntryData> legacy_entries_;
std::vector<LegacyMapIterator> legacy_map_cursors_;
uint32_t legacy_map_count_ = 0;

void legacy_map_roots(std::vector<gc::Ref>& roots) const {
    const auto keep = [&](const LegacyEntryData& entry) {
        for (const auto element : {entry.key, entry.value})
            if (element.bits && (element.kind == Kind::Object || element.kind == Kind::Array))
                roots.push_back(element.bits);
    };
    for (const auto& map : legacy_maps_) {
        roots.push_back(map.first);
        for (const auto& entry : map.second.entries) keep(entry);
    }
    for (const auto& box : legacy_entry_boxes_) {
        roots.push_back(box.first);
        keep(box.second);
    }
    for (const auto& entry : legacy_entries_) keep(entry);
    for (const auto& cursor : legacy_map_cursors_) keep(cursor.current);
}

static LegacyElement legacy_map_element(Value value, Location site) {
    if (value.bits && value.kind != Kind::String && value.kind != Kind::Object && value.kind != Kind::Array)
        site.error(5, "unsupported dictionary element");
    return {value.bits, value.bits ? value.kind : Kind::Object};
}

static Value legacy_object(LegacyElement item) { return {item.bits, item.bits ? item.kind : Kind::Object}; }

Value legacy_new_entry(const LegacyEntryData& entry, Location site) {
    if (legacy_entries_.size() >= legacy_limit) site.error(7, "DictionaryEntry value limit");
    legacy_entries_.push_back(entry);
    return {static_cast<uint32_t>(legacy_entries_.size()), Kind::LegacyEntry};
}

LegacyEntryData legacy_read_entry(Value value) const {
    return value.bits ? legacy_entries_.at(value.bits - 1) : LegacyEntryData{};
}

Value legacy_box_entry(const LegacyEntryData& entry, Location site) {
    if (legacy_entry_boxes_.size() >= legacy_limit) site.error(7, "DictionaryEntry object limit");
    const auto id = storage_.object(0);
    legacy_entry_boxes_.emplace(id, entry);
    return {id, Kind::Object};
}

Value legacy_entry_call(LegacyMapOp op, Value receiver, const std::vector<Value>& args, Location site) {
    using Op = LegacyMapOp;
    if (op == Op::Construct)
        return legacy_new_entry({legacy_map_element(args[0], site), legacy_map_element(args[1], site)}, site);
    auto& target = slot(receiver, site);
    auto entry = legacy_read_entry(target);
    if (op == Op::Key || op == Op::Value) return legacy_object(op == Op::Key ? entry.key : entry.value);
    if (op == Op::Deconstruct) {
        slot(args[0], site) = legacy_object(entry.key);
        slot(args[1], site) = legacy_object(entry.value);
        return {};
    }
    if (op == Op::SetKey) entry.key = legacy_map_element(args[0], site);
    else if (op == Op::SetValue) entry.value = legacy_map_element(args[0], site);
    else site.error(3, "invalid DictionaryEntry operation");
    target = legacy_new_entry(entry, site);
    return {};
}

Value legacy_map_step(uint32_t id, ArrayOp op, Location site) {
    auto& cursor = legacy_map_cursors_.at((id ^ legacy_map_cursor_tag) - 1);
    const auto& source = legacy_maps_.at(cursor.root);
    if (op == ArrayOp::Current) {
        if (cursor.position < 0 || !cursor.current.key.bits) site.error(6, "System.InvalidOperationException");
        return legacy_box_entry(cursor.current, site);
    }
    if (cursor.version != source.version) site.error(6, "System.InvalidOperationException");
    if (op == ArrayOp::Reset) {
        cursor.position = -1;
        cursor.current = {};
        return {};
    }
    if (op != ArrayOp::MoveNext) site.error(3, "invalid dictionary cursor operation");
    const auto count = static_cast<int32_t>(source.entries.size());
    if (cursor.position < count) ++cursor.position;
    if (cursor.position >= count) {
        cursor.current = {};
        return Value::number(0);
    }
    cursor.current = source.entries[cursor.position];
    return Value::number(1);
}

Value legacy_map_current(uint32_t id, LegacyMapOp op, Location site) {
    const auto& cursor = legacy_map_cursors_.at((id ^ legacy_map_cursor_tag) - 1);
    if (cursor.position < 0 || !cursor.current.key.bits) site.error(6, "System.InvalidOperationException");
    if (op == LegacyMapOp::Entry) return legacy_new_entry(cursor.current, site);
    return legacy_object(op == LegacyMapOp::Key ? cursor.current.key : cursor.current.value);
}

void legacy_map_project(LegacyMapState& root, uint32_t& id, bool keys, Location site) {
    if (!id) {
        if (legacy_lists_.size() >= 4096) site.error(7, "dictionary view limit");
        id = storage_.object(0);
        auto& view = legacy_lists_[id];
        view.root = id;
        view.fixed = true;
        view.read_only = true;
    }
    auto& view = legacy_lists_.at(id);
    const auto count = static_cast<uint32_t>(root.entries.size());
    if (count > legacy_limit - legacy_capacity_ + view.capacity) site.error(7, "dictionary view element limit");
    legacy_capacity_ = legacy_capacity_ - view.capacity + count;
    view.capacity = count;
    view.version = root.version;
    view.data.clear();
    for (const auto& entry : root.entries) view.data.push_back(keys ? entry.key : entry.value);
}

void legacy_map_changed(LegacyMapState& root, Location site) {
    ++root.version;
    if (root.keys) legacy_map_project(root, root.keys, true, site);
    if (root.values) legacy_map_project(root, root.values, false, site);
}

Value legacy_map_owner(uint32_t family, uint32_t root, Location site) {
    if (legacy_maps_.size() >= 4096) site.error(7, "dictionary descriptor limit");
    const auto id = storage_.object(0);
    auto& result = legacy_maps_[id];
    result.family = family;
    result.root = root ? root : id;
    return {id, Kind::Object};
}

#include "vm/typed/legacy_map_ops.inc"
