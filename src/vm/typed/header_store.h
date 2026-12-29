#ifndef NOVACLR_VM_TYPED_HEADER_STORE_H
#define NOVACLR_VM_TYPED_HEADER_STORE_H

#include "vm/typed/array_bind.h"
#include "vm/typed/binary.h"
#include "vm/typed/header_text.h"

#include <algorithm>
#include <vector>

namespace novaclr::vm::typed::header_record {

class Store final {
    struct Entry {
        uint32_t key;
        std::vector<uint32_t> values;
    };
    enum class Mode { Unset, Request, Response };
    struct Collection {
        bool web;
        Mode mode = Mode::Unset;
        uint32_t all = 0;
        std::vector<Entry> items;
        uint32_t version = 0;
    };
    struct Cursor {
        uint32_t collection;
        uint32_t version;
        int32_t index;
    };

    // A keys view references the same collection and remains live on mutation.
    static constexpr uint32_t tag = 0x20000000u, view = 0x01000000u;
    std::vector<Collection> data_;
    std::vector<Cursor> cursors_;
    static constexpr uint32_t cursor_tag = 0x22000000u;
    size_t insertions_ = 0;
    size_t work_ = 32u * 1024u * 1024u;

    void charge(size_t units) {
        if (units > work_) throw StorageError{7, "name collection work budget exhausted"};
        work_ -= units;
    }
    Collection& get(uint32_t id) {
        if (!id) throw StorageError{6, "System.NullReferenceException"};
        const auto index = id - tag - 1u;
        if (index >= data_.size()) throw StorageError{5, "invalid name collection handle"};
        return data_[index];
    }

    size_t find(const Collection& data, uint32_t key, const StringPool& strings) {
        const auto& items = data.items;
        for (size_t i = 0; i < items.size(); ++i) {
            const auto current = items[i].key;
            charge(1);
            if (current == key) return i;
            if (!current || !key) continue;
            const auto& a = strings.text(current);
            const auto& b = strings.text(key);
            charge(std::min(a.size(), b.size()));
            if (!compare_char_text(a, b, true)) return i;
        }
        return items.size();
    }

    static uint32_t array(const std::vector<uint32_t>& items, StringPool& strings) {
        const auto count = static_cast<int32_t>(items.size());
        const auto id = strings.new_array(count);
        for (int32_t i = 0; i < count; ++i) strings.set_element(id, i, items[i]);
        return id;
    }

    static uint32_t joined(const Entry& entry, StringPool& strings) {
        const auto& values = entry.values;
        if (values.empty()) return 0;
        if (values.size() == 1) return values.front();
        return strings.join_array(values, u",", 0, static_cast<uint32_t>(values.size()));
    }

    void change(Collection& data, Op op, uint32_t key, uint32_t value, StringPool& strings) {
        if (data.web) {
            if (!key || ((op == Op::Remove || op == Op::Set) && strings.text(key).empty()))
                throw BadArgument{"System.ArgumentNullException", u"name"};
            if (op != Op::Line && strings.text(key).empty())
                throw BadArgument{"System.ArgumentException", u"name"};
            validate_name(strings.text(key));
            if (op != Op::Remove) {
                const Text raw = value ? Text(strings.text(value)) : Text{};
                const auto text = checked_value(raw);
                if (!value || text.size() != raw.size()) value = strings.create(text);
            }
        }
        const auto index = find(data, key, strings);
        auto& items = data.items;
        data.all = 0;
        if (op == Op::Remove) {
            ++data.version;
            if (index < items.size()) items.erase(items.begin() + index);
            return;
        }
        if (++insertions_ > 65536) throw StorageError{7, "name collection insertion budget exhausted"};
        if (index == items.size() || op == Op::Set) ++data.version;
        if (index == items.size()) {
            if (items.size() >= 4096) throw StorageError{7, "name collection key budget exhausted"};
            items.push_back({key, {}});
        }
        auto& values = items[index].values;
        if (op == Op::Set) values.assign(1, value);
        else if (value) values.push_back(value);
    }

    void merge(Collection& target, uint32_t source, StringPool& strings) {
        if (!source) throw BadArgument{"System.ArgumentNullException", u"c"};
        // Snapshot the value handles so that Add(this) visits each value once.
        const auto entries = get(source).items;
        for (const auto& item : entries) {
            if (item.values.empty()) change(target, Op::Add, item.key, 0, strings);
            for (const auto value : item.values) change(target, Op::Add, item.key, value, strings);
        }
    }

    static std::u16string render(const Collection& data, const StringPool& strings) {
        std::u16string output;
        const auto append = [&](Text part) {
            if (part.size() > 65519u - output.size())
                throw StorageError{7, "header text budget exhausted"};
            output.append(part);
        };
        for (const auto& item : data.items) {
            append(strings.text(item.key));
            append(u": ");
            for (size_t i = 0; i < item.values.size(); ++i) {
                if (i) append(u",");
                append(strings.text(item.values[i]));
            }
            append(u"\r\n");
        }
        append(u"\r\n");
        return output;
    }

public:
    static bool owns(uint32_t id) { return (id & 0xfe000000u) == tag; }
    static bool cursor(uint32_t id) { return (id & 0xff000000u) == cursor_tag; }

    Number advance(uint32_t id, ArrayOp op) {
        const auto index = id - cursor_tag - 1u;
        if (index >= cursors_.size()) throw StorageError{5, "invalid name enumerator"};
        auto& state = cursors_[index];
        auto& data = get(state.collection);
        const auto count = static_cast<int32_t>(data.items.size());
        // Current reads the live key at the previous position. Only MoveNext
        // and Reset validate the captured version.
        if (op == ArrayOp::Current) {
            if (state.index < 0 || state.index >= count)
                throw StorageError{6, "System.InvalidOperationException"};
            return {Kind::String, data.items[state.index].key};
        }
        if (state.version != data.version) throw StorageError{6, "System.InvalidOperationException"};
        if (op == ArrayOp::Reset) {
            state.index = -1;
            return {Kind::Void, 0};
        }
        if (op != ArrayOp::MoveNext) throw StorageError{5, "invalid name enumerator operation"};
        if (state.index < count) ++state.index;
        return {Kind::I32, static_cast<uint32_t>(state.index < count)};
    }

    uint32_t describe(uint32_t id, StringPool& strings) {
        if (id & view) return strings.create(u"System.Collections.Specialized.NameObjectCollectionBase+KeysCollection");
        const auto& data = get(id);
        if (!data.web) return strings.create(u"System.Collections.Specialized.NameValueCollection");
        return strings.create(render(data, strings));
    }

    uint32_t invoke(const Call& call, uint32_t receiver, uint32_t a, uint32_t b,
                    StringPool& strings, Bytes& bytes) {
        auto op = static_cast<Op>(call.id);
        if (op == Op::New) {
            const auto& parameters = call.signature.parameters;
            if (!parameters.empty() && parameters.front().kind == Kind::I32 && a > INT32_MAX)
                throw BadArgument{"System.ArgumentOutOfRangeException", u"capacity"};
            if (data_.size() >= 8192) throw StorageError{7, "name collection budget exhausted"};
            Collection data{call.owner.token == Web, Mode::Unset, 0, {}};
            if (!parameters.empty() && parameters.back().kind == Kind::IoRecord)
                merge(data, parameters.size() == 1 ? a : b, strings);
            data_.push_back(std::move(data));
            return tag + static_cast<uint32_t>(data_.size());
        }

        auto& data = get(call.owner.token == Keys ? receiver & ~view : receiver);
        auto& items = data.items;
        if (op >= Op::RequestGet && op <= Op::ResponseRemove) {
            const bool request = op <= Op::RequestRemove;
            const auto mode = request ? Mode::Request : Mode::Response;
            if (data.mode != Mode::Unset && data.mode != mode)
                throw StorageError{6, "System.InvalidOperationException"};
            data.mode = mode;
            a = strings.create(field_name(request, a));
            if (op == Op::RequestGet || op == Op::ResponseGet) op = Op::Get;
            else if (op == Op::RequestRemove || op == Op::ResponseRemove) op = Op::Remove;
            else if (op == Op::RequestSet || op == Op::ResponseSet) op = Op::Set;
            else op = Op::Add;
        }
        switch (op) {
        case Op::Count: return static_cast<uint32_t>(items.size());
        case Op::View: return receiver | view;
        case Op::Has:
            return !data.web && std::any_of(items.begin(), items.end(), [](const Entry& e) { return e.key != 0; });
        case Op::All: {
            if (!data.all) {
                std::vector<uint32_t> names;
                for (const auto& item : items) names.push_back(item.key);
                data.all = array(names, strings);
            }
            return data.all;
        }
        case Op::Clear: data.all = 0; ++data.version; items.clear(); return 0;
        case Op::Enumerate:
            if (cursors_.size() >= 65536) throw StorageError{7, "name enumerator budget exhausted"};
            cursors_.push_back({receiver & ~view, data.version, -1});
            return cursor_tag + static_cast<uint32_t>(cursors_.size());
        case Op::Copy: {
            if (!a) throw BadArgument{"System.ArgumentNullException", u"dest"};
            if (b > INT32_MAX) throw BadArgument{"System.ArgumentOutOfRangeException", u"index"};
            const auto length = static_cast<uint32_t>(strings.array_length(a));
            if (b > length || items.size() > length - b)
                throw BadArgument{"System.ArgumentException", {}};
            for (const auto& item : items) strings.set_element(a, static_cast<int32_t>(b++), joined(item, strings));
            return 0;
        }
        case Op::Merge: merge(data, a, strings); return 0;
        case Op::Line: {
            if (!a || strings.text(a).empty()) throw BadArgument{"System.ArgumentNullException", u"header"};
            const Text line = strings.text(a);
            const auto colon = line.find(u':');
            if (colon == Text::npos) throw BadArgument{"System.ArgumentException", u"header"};
            a = strings.create(line.substr(0, colon));
            b = strings.create(line.substr(colon + 1));
            break;
        }
        case Op::Add: case Op::Set: case Op::Remove: break;
        case Op::At: case Op::Key: case Op::ValuesAt:
            if (a >= items.size()) throw BadArgument{"System.ArgumentOutOfRangeException", u"index"};
            if (op == Op::Key) return items[a].key;
            if (op == Op::At) return joined(items[a], strings);
            return items[a].values.empty() ? 0 : array(items[a].values, strings);
        case Op::Get: case Op::Values: {
            if (op == Op::Values && data.web && !a) throw BadArgument{"System.ArgumentNullException", u"key"};
            const auto index = find(data, a, strings);
            if (index == items.size()) return 0;
            const auto& entry = items[index];
            if (op == Op::Get) return joined(entry, strings);
            if (entry.values.empty()) return 0;
            if (!data.web || !list_field(strings.text(a))) return array(entry.values, strings);
            std::vector<uint32_t> parts;
            for (const auto value : entry.values) split_values(parts, strings.text(value), strings);
            return array(parts, strings);
        }
        case Op::Render: return describe(receiver, strings);
        case Op::Bytes: {
            const auto text = render(data, strings);
            const auto output = bytes.create(static_cast<int32_t>(text.size()));
            for (uint32_t i = 0; i < text.size(); ++i)
                bytes.write(output, i, static_cast<uint8_t>(text[i] < 128 ? text[i] : u'?'));
            return output;
        }
        default: throw StorageError{5, "invalid name collection operation"};
        }
        change(data, op, a, b, strings);
        return 0;
    }
};

} // namespace novaclr::vm::typed::header_record
#endif
