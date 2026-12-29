#ifndef NOVACLR_VM_TYPED_CERTIFICATE_VALUES_H
#define NOVACLR_VM_TYPED_CERTIFICATE_VALUES_H

#include "vm/typed/binary.h"
#include "vm/typed/distinguished_name.h"
#include "vm/typed/strings.h"
#include <array>
#include <deque>

namespace novaclr::vm::typed::cert_data {

using Arguments = std::array<uint32_t, 4>;

inline Buffer buffer(const Bytes& bytes, uint32_t raw) {
    const auto size = bytes.size(raw);
    bounded(size);
    Buffer result(size);
    for (uint32_t i = 0; i < size; ++i) result[i] = bytes.read(raw, i);
    return result;
}

inline uint32_t store(Bytes& bytes, const Buffer& data) {
    bounded(data.size());
    const auto raw = bytes.create(static_cast<int32_t>(data.size()));
    for (uint32_t i = 0; i < data.size(); ++i) bytes.write(raw, i, data[i]);
    return raw;
}

inline uint32_t snapshot(Bytes& bytes, BinaryView view) {
    bounded(view.count);
    if (view.count) {
        const auto size = bytes.size(view.array);
        if (view.index > size || view.count > size - view.index) throw StorageError{3, "invalid byte span"};
    }
    const auto raw = bytes.create(static_cast<int32_t>(view.count));
    for (uint32_t i = 0; i < view.count; ++i) bytes.write(raw, i, bytes.read(view.array, view.index + i));
    return raw;
}

inline uint32_t duplicate(Bytes& bytes, uint32_t raw, const char16_t* parameter = u"value") {
    require(raw, parameter);
    return store(bytes, buffer(bytes, raw));
}

inline const char16_t* extension_oid(Role role) {
    switch (role) {
    case Role::Basic: return u"2.5.29.19";
    case Role::Usage: return u"2.5.29.15";
    case Role::Enhanced: return u"2.5.29.37";
    case Role::Subject: return u"2.5.29.14";
    default: throw StorageError{3, "invalid extension type"};
    }
}

inline Buffer parse_identifier(View text) {
    Buffer output;
    int high = -1;
    for (auto c : text) {
        if (whitespace(c)) continue;
        const auto digit = c >= u'0' && c <= u'9' ? c - u'0' :
                           upper(c) >= u'A' && upper(c) <= u'F' ? upper(c) - u'A' + 10 : 255;
        if (high < 0) high = digit;
        else {
            output.push_back(static_cast<uint8_t>((high << 4) | digit));
            high = -1;
        }
    }
    return output;
}

struct Record {
    Role role;
    uint32_t value = 0;
    uint32_t friendly = 0;
    uint32_t oid = 0;
    uint32_t raw = 0;
    bool critical = false;
    bool defaults = false;
    bool decoded = false;
    Constraints constraints{};
    uint32_t parent = 0;
    uint32_t cursor = 0;
    std::vector<uint32_t> items;
    std::vector<Buffer> sets;
    explicit Record(Role kind) : role(kind) {}
};

class Records final {
    std::deque<Record> entries_;
    size_t elements_ = 0;
    size_t encoded_ = 0;

    uint32_t add(Role role) {
        if (entries_.size() >= 16384) throw StorageError{7, "certificate object limit"};
        entries_.emplace_back(role);
        return static_cast<uint32_t>(entries_.size());
    }

    Record& at(uint32_t index) {
        if (!index) throw StorageError{6, "System.NullReferenceException"};
        if (index > entries_.size()) throw StorageError{3, "invalid certificate object"};
        return entries_[index - 1];
    }

    uint32_t oid(uint32_t value, uint32_t friendly = 0) {
        const auto id = add(Role::Id);
        at(id).value = value;
        at(id).friendly = friendly;
        return id;
    }

    uint32_t resolve(uint32_t key, StringPool& strings) {
        require(key, u"friendlyName");
        const auto number = number_for(strings.text(key));
        return number.empty() ? key : strings.create(number);
    }

    uint32_t identifier(Op op, uint32_t key, uint32_t group, StringPool& strings) {
        require(key, op == Op::FromName ? u"friendlyName" : u"oidValue");
        if (group && group != 5) invalid_data();
        const auto text = strings.text(key);
        const auto resolved = op == Op::FromName ? number_for(text) : label_for(text);
        if (resolved.empty()) invalid_data();
        const auto mapped = strings.create(resolved);
        return op == Op::FromName ? oid(mapped, key) : oid(key, mapped);
    }

    void assign_oid(Record& item, Op op, uint32_t input, StringPool& strings) {
        auto& target = op == Op::SetValue ? item.value : item.friendly;
        if (target && (!input || strings.text(target) != strings.text(input)))
            throw Error{"System.PlatformNotSupportedException"};
        target = input;
        if (op == Op::SetFriendly && !item.value && input) {
            const auto number = number_for(strings.text(input));
            if (!number.empty()) item.value = strings.create(number);
        }
    }

    void copy(Record& item, uint32_t source_id, Bytes& bytes, bool constructor) {
        require(source_id, u"asnEncodedData");
        const auto& source = at(source_id);
        if (extension(item.role) && !extension(source.role)) invalid_argument();
        item.oid = source.oid;
        item.raw = duplicate(bytes, source.raw);
        item.defaults = false;
        if (extension(item.role)) {
            item.decoded = false;
            item.value = 0;
        }
        if (extension(item.role)) item.critical = source.critical;
        if (constructor && item.role == Role::Name && source.role == Role::Name) item.value = source.value;
    }

    Buffer enhanced(uint32_t list, StringPool& strings) {
        require(list, u"enhancedKeyUsages");
        Buffer data;
        for (const auto element : at(list).items) {
            const auto id = at(element).value;
            if (!id) invalid_data();
            append(data, encode_id(strings.text(id)));
        }
        return encode(48, data);
    }

    void reserve(size_t count) {
        if (count > 65536 - elements_) throw StorageError{7, "certificate collection limit"};
        elements_ += count;
    }

    uint32_t push(Record& collection, uint32_t value) {
        if (collection.role == Role::Items) require(value, u"asnEncodedData");
        if (collection.role == Role::Extensions) require(value, u"extension");
        reserve(1);
        collection.items.push_back(value);
        return static_cast<uint32_t>(collection.items.size() - 1);
    }

    uint32_t read_enhanced(Record& source, StringPool& strings, const Bytes& bytes) {
        if (!source.defaults && !source.decoded) {
            const auto cached = add(Role::Ids);
            const auto data = buffer(bytes, source.raw);
            auto sequence = Reader(data).single(48);
            while (sequence.size()) push(at(cached), oid(strings.create(decode_id(sequence.read(6)))));
            source.value = cached;
            source.decoded = true;
        }
        const auto id = add(Role::Ids);
        if (source.value) {
            const auto& values = at(source.value).items;
            reserve(values.size());
            at(id).items = values;
        }
        return id;
    }

    void make_extension(Record& item, Type first, const Arguments& a, size_t count,
                        StringPool& strings, Bytes& bytes, bool snapshot_input = false) {
        const auto role = item.role;
        item.critical = count && a[count - 1];
        if (role == Role::Extension) {
            if (first == type(Role::Data)) {
                const auto& source = at(a[0]);
                item.oid = source.oid;
                item.raw = duplicate(bytes, source.raw);
            } else {
                item.oid = first.kind == Kind::String ? oid(resolve(a[0], strings)) : a[0];
                item.raw = snapshot_input ? a[1] : duplicate(bytes, a[1], u"rawData");
            }
            if (!item.oid || !at(item.oid).value) require(0, u"oid.Value");
            if (strings.text(at(item.oid).value).empty()) invalid_argument(u"oid.Value");
            return;
        }
        item.oid = oid(strings.create(extension_oid(role)));
        if (!count) {
            item.raw = bytes.create(0);
            item.defaults = true;
        } else if (first == type(Role::Data)) item.raw = duplicate(bytes, at(a[0]).raw);
        else if (role == Role::Basic) item.raw = store(bytes, basic_data(a[0] != 0, a[1] != 0, a[2]));
        else if (role == Role::Usage) item.raw = store(bytes, usage_data(a[0]));
        else if (role == Role::Enhanced) item.raw = store(bytes, enhanced(a[0], strings));
        else {
            require(a[0], u"subjectKeyIdentifier");
            auto key = first.kind == Kind::String ? parse_identifier(strings.text(a[0])) : buffer(bytes, a[0]);
            if (key.empty()) invalid_argument(u"subjectKeyIdentifier");
            item.raw = store(bytes, encode(4, key));
        }
    }

    uint32_t create(const Call& call, const Arguments& a, StringPool& strings, Bytes& bytes) {
        const auto role = static_cast<Role>(call.owner.token);
        const auto count = call.signature.parameters.size();
        const auto first = count ? call.signature.parameters.front() : Type{};
        if (role == Role::Id) {
            if (!count) return oid(0);
            if (count == 2) return oid(a[0], a[1]);
            if (first.kind == Kind::String) return oid(resolve(a[0], strings));
            require(a[0], u"oid");
            return oid(at(a[0]).value, at(a[0]).friendly);
        }
        const auto id = add(role);
        auto& item = at(id);
        if (extension(role)) {
            const bool snapshot_input = count == 3 && call.signature.parameters[1].kind == Kind::ReadOnlyByteSpan;
            make_extension(item, first, a, count, strings, bytes, snapshot_input);
        }
        else if (role == Role::Data || role == Role::Name) {
            if (first == type(Role::Data) || first == type(Role::Name))
                copy(item, a[0], bytes, first == type(Role::Name));
            else if (role == Role::Name && first.kind == Kind::String) {
                require(a[0], u"distinguishedName");
                item.value = a[0];
                item.oid = oid(0);
                item.raw = store(bytes, parse_name(strings.text(a[0]), count == 1 ? 1 : a[1]));
            } else {
                if (count == 2) item.oid = first.kind == Kind::String ? oid(resolve(a[0], strings)) : a[0];
                else if (role == Role::Name) item.oid = oid(0);
                item.raw = call.signature.parameters.back().kind == Kind::ReadOnlyByteSpan
                    ? a[count - 1] : duplicate(bytes, a[count - 1]);
            }
        } else if (role == Role::Items && count) {
            reserve(1);
            item.items.push_back(a[0]);
        }
        return id;
    }

    uint32_t index(const Record& item, uint32_t slot) {
        if (slot >= item.items.size()) throw Error{"System.ArgumentOutOfRangeException", u"index"};
        return item.items[slot];
    }

    uint32_t lookup(const Record& item, uint32_t key, StringPool& strings) {
        const auto number = resolve(key, strings);
        for (auto id : item.items) {
            const auto& value = at(id);
            const auto object = item.role == Role::Ids ? id : value.oid;
            if (object && at(object).value && strings.text(at(object).value) == strings.text(number)) return id;
        }
        return 0;
    }

    void copy_to(const Record& item, uint32_t array, uint32_t offset) {
        require(array, u"array");
        auto& target = at(array).items;
        if (offset >= target.size()) throw Error{"System.ArgumentOutOfRangeException", u"index"};
        if (item.items.size() > target.size() - offset) invalid_argument(u"destinationArray");
        std::copy(item.items.begin(), item.items.end(), target.begin() + offset);
    }

    Text format(const Record& item, bool multiline, StringPool& strings, const Bytes& bytes) {
        const auto raw = buffer(bytes, item.raw);
        if (item.role == Role::Name) return render_name(raw, 0, multiline);
        if (raw.empty()) return {};
        const auto id = item.oid ? at(item.oid).value : 0;
        const auto number = id ? View(strings.text(id)) : View{};
        if (number == u"2.5.29.14") {
            auto result = hex(Reader(raw).single(4), false);
            for (auto& c : result) if (c >= u'A' && c <= u'F') c = static_cast<char16_t>(c + 32);
            if (multiline) result += u"\r\n";
            return result;
        }
        if (number == u"2.5.29.19") {
            const auto value = read_basic(raw);
            Text result = value.authority ? u"Subject Type=CA" : u"Subject Type=End Entity";
            result += multiline ? u"\r\nPath Length Constraint=" : u", Path Length Constraint=";
            result += value.has_path ? decimal(value.path) : Text(u"None");
            if (multiline) result += u"\r\n";
            return result;
        }
        if (number == u"2.5.29.15" || number == u"2.5.29.37")
            throw StorageError{5, "localized usage format unsupported"};
        return hex(Reader(raw), true);
    }

public:
    uint32_t new_array(int32_t count) {
        if (count < 0) throw StorageError{6, "System.OverflowException"};
        reserve(static_cast<size_t>(count));
        const auto id = add(Role::None);
        at(id).items.resize(static_cast<size_t>(count));
        return id;
    }

    uint32_t length(uint32_t array) { return static_cast<uint32_t>(at(array).items.size()); }

    uint32_t& element(uint32_t array, uint32_t position) {
        if (position >= length(array)) throw StorageError{6, "System.IndexOutOfRangeException"};
        return at(array).items[position];
    }

    uint32_t invoke(const Call& call, uint32_t receiver, const Arguments& a, StringPool& strings, Bytes& bytes) {
        const auto op = static_cast<Op>(call.id);
        if (op == Op::Create) return create(call, a, strings, bytes);
        if (op == Op::FromName || op == Op::FromValue) return identifier(op, a[0], a[1], strings);
        if (op == Op::EndEntity) {
            const auto id = add(Role::Basic);
            make_extension(at(id), {Kind::I32}, {0, 0, 0, a[0]}, 4, strings, bytes);
            return id;
        }
        auto& item = at(receiver);
        if (op >= Op::Common && op <= Op::State) {
            auto data = builder_field(op, a[0], a[0] ? View(strings.text(a[0])) : View{});
            bounded(encoded_ + data.size());
            if (item.sets.size() >= 4096) throw StorageError{7, "directory name field limit"};
            encoded_ += data.size();
            item.sets.push_back(std::move(data));
            return 0;
        }
        switch (op) {
        case Op::Value: return item.value;
        case Op::SetValue: case Op::SetFriendly:
            assign_oid(item, op, a[0], strings);
            return 0;
        case Op::Friendly:
            if (!item.friendly && item.value) {
                const auto label = label_for(strings.text(item.value));
                if (!label.empty()) item.friendly = strings.create(label);
            }
            return item.friendly;
        case Op::GetId: return item.oid;
        case Op::SetId: item.oid = a[0]; return 0;
        case Op::GetRaw: return item.raw;
        case Op::SetRaw: item.raw = duplicate(bytes, a[0]); return 0;
        case Op::Copy: copy(item, a[0], bytes, false); return 0;
        case Op::Format: return strings.create(format(item, a[0] != 0, strings, bytes));
        case Op::GetName:
            if (!item.value) item.value = strings.create(render_name(buffer(bytes, item.raw), 1, false));
            return item.value;
        case Op::Decode: return strings.create(render_name(buffer(bytes, item.raw), a[0], false));
        case Op::Build: {
            const auto id = add(Role::Name);
            at(id).oid = oid(0);
            at(id).raw = store(bytes, name_data(item.sets, true));
            return id;
        }
        case Op::Critical: return item.critical;
        case Op::SetCritical: item.critical = a[0] != 0; return 0;
        case Op::Authority: case Op::HasPath: case Op::Path: {
            if (item.defaults) return 0;
            if (!item.decoded) {
                item.constraints = read_basic(buffer(bytes, item.raw));
                item.decoded = true;
            }
            const auto& value = item.constraints;
            if (op == Op::Authority) return value.authority;
            return op == Op::HasPath ? static_cast<uint32_t>(value.has_path) : value.path;
        }
        case Op::Usages:
            if (!item.defaults && !item.decoded) {
                item.value = read_usage(buffer(bytes, item.raw));
                item.decoded = true;
            }
            return item.value;
        case Op::EnhancedUsages: return read_enhanced(item, strings, bytes);
        case Op::SubjectId:
            if (item.defaults) return 0;
            if (!item.value) item.value = strings.create(hex(Reader(buffer(bytes, item.raw)).single(4), false));
            return item.value;
        case Op::Add: return push(item, a[0]);
        case Op::Remove: {
            require(a[0], u"asnEncodedData");
            const auto it = std::find(item.items.begin(), item.items.end(), a[0]);
            if (it != item.items.end()) item.items.erase(it);
            return 0;
        }
        case Op::Count: return static_cast<uint32_t>(item.items.size());
        case Op::Synchronized: return 0;
        case Op::Item: return index(item, a[0]);
        case Op::Lookup: return lookup(item, a[0], strings);
        case Op::CopyTo: copy_to(item, a[0], a[1]); return 0;
        case Op::Enumerate: {
            const auto id = add(static_cast<Role>(call.signature.result.token));
            at(id).parent = receiver;
            return id;
        }
        case Op::Move:
            if (item.cursor >= at(item.parent).items.size()) return 0;
            ++item.cursor;
            return 1;
        case Op::Reset: item.cursor = 0; return 0;
        case Op::Current: return index(at(item.parent), item.cursor - 1);
        default: throw StorageError{3, "invalid certificate data operation"};
        }
    }
};

}  // namespace novaclr::vm::typed::cert_data
#endif
