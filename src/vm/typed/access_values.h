#ifndef NOVACLR_VM_TYPED_ACCESS_VALUES_H
#define NOVACLR_VM_TYPED_ACCESS_VALUES_H

#include "vm/typed/access_bind.h"
#include "vm/typed/binary.h"
#include "vm/typed/strings.h"

#include <algorithm>
#include <array>
#include <deque>
#include <string>
#include <vector>

namespace novaclr::vm::typed::access_model {

using Arguments = std::array<uint32_t, 6>;

struct Error {
    const char* reason;
    const char16_t* parameter;
};

// Numeric revision-1 SID value. No identity translation or native security
// handles are involved. The authority is big-endian, the subauthorities little-endian.
struct Sid {
    uint64_t authority = 0;
    std::vector<uint32_t> parts;

    uint32_t size() const { return 8 + 4 * static_cast<uint32_t>(parts.size()); }

    uint32_t hash() const {
        uint32_t value = static_cast<uint32_t>(authority) ^ static_cast<uint32_t>(authority >> 32);
        for (const auto part : parts) value ^= part;
        return value;
    }

    std::u16string format() const {
        std::string data = "S-1-" + std::to_string(authority);
        for (const auto part : parts) data += "-" + std::to_string(part);
        return {data.begin(), data.end()};
    }

    uint32_t compare(const Sid& other) const {
        if (authority != other.authority) return authority < other.authority ? UINT32_MAX : 1u;
        if (parts.size() != other.parts.size()) return parts.size() < other.parts.size() ? UINT32_MAX : 1u;
        for (size_t i = 0; i < parts.size(); ++i)
            if (parts[i] != other.parts[i]) return parts[i] - other.parts[i];
        return 0;
    }

    static uint64_t number(std::u16string_view text, uint64_t limit) {
        uint32_t radix = 10;
        if (text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
            radix = 16;
            text.remove_prefix(2);
        }
        if (text.empty()) throw Error{"System.ArgumentException", u"sddlForm"};
        uint64_t value = 0;
        for (const auto c : text) {
            uint32_t digit = 16;
            if (c >= '0' && c <= '9') digit = c - '0';
            else if (c >= 'a' && c <= 'f') digit = c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') digit = c - 'A' + 10;
            if (digit >= radix) throw Error{"System.ArgumentException", u"sddlForm"};
            value = std::min(limit, value * radix + digit);
        }
        return value;
    }

    void parse(std::u16string_view input) {
        if (input.size() < 7 || (input[0] != 'S' && input[0] != 's') || input[1] != '-' || input[3] != '-')
            throw Error{"System.ArgumentException", u"sddlForm"};
        if (input[2] != '1') throw Error{"System.ArgumentException", u"binaryForm"};
        input.remove_prefix(4);
        const auto delimiter = input.find(u'-');
        if (delimiter == input.npos) throw Error{"System.ArgumentException", u"sddlForm"};
        authority = number(input.substr(0, delimiter), 0xffffffffffffull);
        input.remove_prefix(delimiter + 1);
        for (;;) {
            if (parts.size() == 15) throw Error{"System.ArgumentException", u"sddlForm"};
            const auto end = input.find(u'-');
            parts.push_back(static_cast<uint32_t>(number(input.substr(0, end), UINT32_MAX)));
            if (end == input.npos) break;
            input.remove_prefix(end + 1);
        }
    }

    void read(const Bytes& bytes, uint32_t array, uint32_t offset) {
        if (!array) throw Error{"System.ArgumentNullException", u"binaryForm"};
        if (offset > INT32_MAX) throw Error{"System.ArgumentOutOfRangeException", u"offset"};
        const auto length = bytes.size(array);
        if (offset > length || length - offset < 8)
            throw Error{"System.ArgumentOutOfRangeException", u"binaryForm"};
        const auto count = bytes.read(array, offset + 1);
        if (bytes.read(array, offset) != 1 || count > 15 || length - offset < 8 + 4u * count)
            throw Error{"System.ArgumentException", u"binaryForm"};
        for (uint32_t i = 2; i < 8; ++i) authority = (authority << 8) | bytes.read(array, offset + i);
        for (uint32_t i = 0; i < count; ++i) {
            uint32_t part = 0;
            for (uint32_t j = 0; j < 4; ++j)
                part |= static_cast<uint32_t>(bytes.read(array, offset + 8 + i * 4 + j)) << (j * 8);
            parts.push_back(part);
        }
    }

    void write(Bytes& bytes, uint32_t array, uint32_t offset) const {
        if (!array) throw Error{"System.ArgumentNullException", u"destinationArray"};
        if (offset > INT32_MAX) throw Error{"System.ArgumentOutOfRangeException", u"destinationIndex"};
        const auto length = bytes.size(array);
        if (offset > length || length - offset < size()) throw Error{"System.ArgumentException", u"destinationArray"};
        bytes.write(array, offset, 1);
        bytes.write(array, offset + 1, static_cast<uint8_t>(parts.size()));
        for (uint32_t i = 0; i < 6; ++i)
            bytes.write(array, offset + 7 - i, static_cast<uint8_t>(authority >> (i * 8)));
        for (uint32_t i = 0; i < parts.size(); ++i) {
            for (uint32_t j = 0; j < 4; ++j)
                bytes.write(array, offset + 8 + i * 4 + j, static_cast<uint8_t>(parts[i] >> (j * 8)));
        }
    }
};

struct Rule {
    uint32_t subject = 0;
    uint32_t rights = 0;
    uint32_t inheritance = 0;
    uint32_t propagation = 0;
    uint32_t mode = 0;

    void initialize(Role role, uint32_t identity_id, const Arguments& args, bool full) {
        subject = identity_id;
        rights = args[1];
        inheritance = full ? args[2] : 0;
        propagation = full ? args[3] : 0;
        mode = full ? args[4] : args[2];
        if (role == Role::FileAccess || role == Role::FileAudit) {
            constexpr uint32_t all = 0x1f01ff, synchronize = 0x100000, delete_children = 0x40;
            if (rights > all) throw Error{"System.ArgumentOutOfRangeException", u"fileSystemRights"};
            if (role == Role::FileAccess) {
                if (mode == 0) rights |= synchronize;
                else if (rights != all && rights != (all & ~delete_children)) rights &= ~synchronize;
            }
        }
        if (!subject) throw Error{"System.ArgumentNullException", u"identity"};
        if (!rights) throw Error{"System.ArgumentException", u"accessMask"};
        if (inheritance > 3) throw Error{"System.ArgumentOutOfRangeException", u"inheritanceFlags"};
        if (propagation > 3) throw Error{"System.ArgumentOutOfRangeException", u"propagationFlags"};
        if (!inheritance) propagation = 0;
        if (audit(role)) {
            if (!mode) throw Error{"System.ArgumentException", u"auditFlags"};
            if (mode > 3) throw Error{"System.ArgumentOutOfRangeException", u"auditFlags"};
        } else if (mode > 1) throw Error{"System.ArgumentOutOfRangeException", u"type"};
    }
};

// The byte layout is an in-memory value representation. No descriptor or
// resource is opened, queried or updated.
struct Entry {
    uint8_t tag = 0;
    uint8_t flags = 0;
    uint32_t mask = 0;
    uint32_t identifier = 0;
    uint32_t qualifier = 0;
    uint32_t compound = 0;
    uint32_t opaque = 0;
    bool callback = false;

    void set_data(uint32_t data, const Bytes& bytes) {
        if (data) {
            const auto length = bytes.size(data);
            if ((length & 3) || length > (tag > 16 ? 65531u : 65459u))
                throw Error{"System.ArgumentOutOfRangeException", u"opaque"};
        }
        opaque = data;
    }

    void set_identifier(uint32_t value) {
        if (!value) throw Error{"System.ArgumentNullException", u"securityIdentifier"};
        identifier = value;
    }

    void initialize(Role role, const Arguments& a, const Bytes& bytes) {
        if (role == Role::Custom) {
            tag = static_cast<uint8_t>(a[0]);
            if (tag <= 16) throw Error{"System.ArgumentOutOfRangeException", u"type"};
            flags = static_cast<uint8_t>(a[1]);
            set_data(a[2], bytes);
            return;
        }
        flags = static_cast<uint8_t>(a[0]);
        set_identifier(a[3]);
        if (role == Role::Compound) {
            tag = 4;
            mask = a[1];
            compound = a[2];
        } else if (role == Role::Common) {
            if (a[1] > 3) throw Error{"System.ArgumentOutOfRangeException", u"qualifier"};
            qualifier = a[1];
            mask = a[2];
            callback = a[4] != 0;
            constexpr uint8_t callback_types[] = {9, 10, 13, 14};
            tag = callback ? callback_types[qualifier] : static_cast<uint8_t>(qualifier);
            set_data(a[5], bytes);
        } else throw StorageError{3, "invalid entry constructor"};
    }

    uint32_t data_length(const Bytes& bytes) const { return opaque ? bytes.size(opaque) : 0; }
    uint32_t header() const { return tag > 16 ? 4 : (tag == 4 ? 12 : 8); }
};

class Records {
    struct Record {
        Role role;
        uint32_t label = 0;
        Sid sid{};
        Rule rule{};
        Entry entry{};
        std::vector<uint32_t> entries{};
    };

    std::deque<Record> records_;
    std::deque<std::vector<uint32_t>> arrays_;
    size_t entries_ = 0;

    uint32_t store(Record item) {
        if (records_.size() >= 32768) throw StorageError{7, "rule data limit"};
        records_.push_back(std::move(item));
        return static_cast<uint32_t>(records_.size());
    }

    Record& get(uint32_t id) {
        if (!id) throw StorageError{6, "System.NullReferenceException"};
        if (id > records_.size()) throw StorageError{3, "invalid rule data slot"};
        return records_[id - 1];
    }

    uint32_t account(uint32_t domain, uint32_t name, bool split, StringPool& strings) {
        const auto parameter = split ? u"accountName" : u"name";
        if (!name) throw Error{"System.ArgumentNullException", parameter};
        const auto& value = strings.text(name);
        if (value.empty() || value.size() > (split ? 256u : 512u)) throw Error{"System.ArgumentException", parameter};
        if (domain) {
            const auto& prefix = strings.text(domain);
            if (prefix.size() > 255) throw Error{"System.ArgumentException", u"domainName"};
            if (!prefix.empty()) name = strings.create(prefix + u"\\" + value);
        }
        return store({Role::Account, name});
    }

    uint32_t create(const Call& call, const Arguments& args, StringPool& strings, Bytes& bytes) {
        Record record{static_cast<Role>(call.owner.token)};
        if (entry_type(call.owner)) {
            record.entry.initialize(record.role, args, bytes);
            return store(std::move(record));
        }
        const auto& p = call.signature.parameters;
        switch (record.role) {
        case Role::Account:
            return p.size() == 1 ? account(0, args[0], false, strings) : account(args[0], args[1], true, strings);
        case Role::Sid:
            if (p.size() == 1) {
                if (!args[0]) throw Error{"System.ArgumentNullException", u"sddlForm"};
                record.sid.parse(strings.text(args[0]));
            } else record.sid.read(bytes, args[0], args[1]);
            record.label = strings.create(record.sid.format());
            break;
        case Role::Collection:
            if (args[0] > INT32_MAX) throw Error{"System.ArgumentOutOfRangeException", u"capacity"};
            if (args[0] > 65536) throw StorageError{7, "identity collection capacity limit"};
            break;
        default:
            if (record.role < Role::FileAccess) throw StorageError{3, "invalid rule constructor"};
            record.rule.initialize(record.role,
                p[0].kind == Kind::String ? account(0, args[0], false, strings) : args[0], args, p.size() == 5);
            break;
        }
        return store(std::move(record));
    }

    uint32_t collection(Record& item, Op op, const Arguments& args, StringPool& strings, const Bytes& bytes) {
        auto& values = item.entries;
        const auto a = args[0], b = args[1];
        switch (op) {
        case Op::Size: return static_cast<uint32_t>(values.size());
        case Op::Item: case Op::Set:
            if (op == Op::Set && !b) throw Error{"System.ArgumentNullException", u"value"};
            if (a >= values.size()) throw Error{"System.ArgumentOutOfRangeException", u"index"};
            if (op == Op::Set) values[a] = b;
            return values[a];
        case Op::Contains: case Op::Remove: {
            if (!a) throw Error{"System.ArgumentNullException", u"identity"};
            const auto it = std::find_if(values.begin(), values.end(), [&](uint32_t v) { return equal(v, a, strings, bytes); });
            if (it == values.end()) return 0;
            if (op == Op::Remove) values.erase(it);
            return 1;
        }
        case Op::Add:
            if (!a) throw Error{"System.ArgumentNullException", u"identity"};
            if (entries_ >= 65536) throw StorageError{7, "identity collection limit"};
            values.push_back(a);
            ++entries_;
            return 0;
        case Op::Clear: values.clear(); return 0;
        case Op::Copy: {
            if (!a) throw Error{"System.ArgumentNullException", u"destinationArray"};
            if (b > INT32_MAX) throw Error{"System.ArgumentOutOfRangeException", u"destinationIndex"};
            auto& destination = arrays_.at(a - 1);
            if (b > destination.size() || values.size() > destination.size() - b)
                throw Error{"System.ArgumentException", u"destinationArray"};
            std::copy(values.begin(), values.end(), destination.begin() + b);
            return 0;
        }
        default: throw StorageError{3, "invalid identity collection operation"};
        }
    }

    uint32_t size(const Entry& entry, const Bytes& bytes) {
        return entry.header() + entry.data_length(bytes) +
               (entry.identifier ? get(entry.identifier).sid.size() : 0);
    }

    std::vector<uint8_t> encode(const Record& item, const Bytes& bytes) {
        const auto& e = item.entry;
        const auto length = size(e, bytes);
        std::vector<uint8_t> data;
        data.reserve(length);
        const auto append = [&](uint32_t value, uint32_t count) {
            for (uint32_t i = 0; i < count; ++i) data.push_back(static_cast<uint8_t>(value >> (8 * i)));
        };
        data.push_back(e.tag);
        data.push_back(e.flags);
        append(length, 2);
        if (e.identifier) {
            append(e.mask, 4);
            if (e.tag == 4) append(e.compound & 0xffffu, 4);
            const auto& sid = get(e.identifier).sid;
            data.push_back(1);
            data.push_back(static_cast<uint8_t>(sid.parts.size()));
            for (uint32_t i = 0; i < 6; ++i)
                data.push_back(static_cast<uint8_t>(sid.authority >> (8 * (5 - i))));
            for (const auto value : sid.parts) append(value, 4);
        }
        for (uint32_t i = 0; i < e.data_length(bytes); ++i) data.push_back(bytes.read(e.opaque, i));
        return data;
    }

    uint32_t decode(const std::vector<uint8_t>& data, Bytes& bytes, StringPool& strings) {
        constexpr Error malformed{"System.ArgumentException", u"binaryForm"};
        if (data.size() < 4 || (data.size() & 3)) throw malformed;
        Record item{Role::Custom};
        auto& e = item.entry;
        e.tag = data[0];
        e.flags = data[1];
        uint32_t pos = 4;
        const auto word = [&]() {
            uint32_t value = 0;
            for (uint32_t j = 0; j < 4; ++j) value |= static_cast<uint32_t>(data[pos++]) << (8 * j);
            return value;
        };
        if (e.tag <= 16) {
            if (e.tag == 4) item.role = Role::Compound;
            else {
                item.role = Role::Common;
                if (e.tag <= 3) e.qualifier = e.tag;
                else if (e.tag == 9 || e.tag == 10 || e.tag == 13 || e.tag == 14) {
                    e.callback = true;
                    e.qualifier = e.tag <= 10 ? e.tag - 9u : e.tag - 11u;
                } else throw StorageError{5, "object-specific entry unsupported"};
            }
            if (data.size() < e.header() + 8) throw malformed;
            e.mask = word();
            if (e.tag == 4) e.compound = word() & 0xffffu;
            if (data[pos++] != 1) throw malformed;
            const auto count = data[pos++];
            if (count > 15 || data.size() < pos + 6u + 4u * count) throw malformed;
            Record id{Role::Sid};
            for (uint32_t i = 0; i < 6; ++i) id.sid.authority = (id.sid.authority << 8) | data[pos++];
            for (uint32_t i = 0; i < count; ++i) id.sid.parts.push_back(word());
            id.label = strings.create(id.sid.format());
            e.identifier = store(std::move(id));
        }
        if (pos != data.size()) {
            const auto length = static_cast<uint32_t>(data.size() - pos);
            if (e.tag == 4 || length > (e.tag > 16 ? 65531u : 65459u)) throw malformed;
            e.opaque = bytes.create(static_cast<int32_t>(length));
            for (uint32_t i = 0; i < length; ++i) bytes.write(e.opaque, i, data[pos + i]);
        }
        return store(std::move(item));
    }

    static uint32_t space(const Bytes& bytes, uint32_t array, uint32_t offset, uint32_t required) {
        if (!array) throw Error{"System.ArgumentNullException", u"binaryForm"};
        if (offset > INT32_MAX) throw Error{"System.ArgumentOutOfRangeException", u"offset"};
        const auto available = bytes.size(array);
        if (offset > available || available - offset < required)
            throw Error{"System.ArgumentOutOfRangeException", u"binaryForm"};
        return available - offset;
    }

    uint32_t from_bytes(uint32_t array, uint32_t offset, Bytes& bytes, StringPool& strings) {
        const auto available = space(bytes, array, offset, 4);
        const auto length = static_cast<uint32_t>(bytes.read(array, offset + 2)) |
                            (static_cast<uint32_t>(bytes.read(array, offset + 3)) << 8);
        if (length > available) throw Error{"System.ArgumentException", u"binaryForm"};
        std::vector<uint8_t> data(length);
        for (uint32_t i = 0; i < length; ++i) data[i] = bytes.read(array, offset + i);
        return decode(data, bytes, strings);
    }

    uint32_t entry_call(Record& item, Op op, const Arguments& a, Bytes& bytes, StringPool& strings) {
        auto& e = item.entry;
        switch (op) {
        case Op::Flags: return e.flags;
        case Op::SetFlags: e.flags = static_cast<uint8_t>(a[0]); break;
        case Op::Tag: return e.tag;
        case Op::Inherited: return (e.flags & 16) != 0;
        case Op::Inheritance: return ((e.flags & 1u) << 1) | ((e.flags & 2u) >> 1);
        case Op::Propagation: return (e.flags >> 2) & 3u;
        case Op::AceAudit: return e.flags >> 6;
        case Op::Qualifier: return e.qualifier;
        case Op::Callback: return e.callback;
        case Op::Mask: return e.mask;
        case Op::SetMask: e.mask = a[0]; break;
        case Op::Identifier: return e.identifier;
        case Op::SetIdentifier: e.set_identifier(a[0]); break;
        case Op::Data: return e.opaque;
        case Op::SetData: e.set_data(a[0], bytes); break;
        case Op::DataLength: return e.data_length(bytes);
        case Op::CompoundType: return e.compound;
        case Op::SetCompoundType: e.compound = a[0]; break;
        case Op::Size: return size(e, bytes);
        case Op::Clone: return decode(encode(item, bytes), bytes, strings);
        case Op::Write: {
            const auto length = size(e, bytes);
            space(bytes, a[0], a[1], length);
            const auto data = encode(item, bytes);
            for (uint32_t i = 0; i < length; ++i) bytes.write(a[0], a[1] + i, data[i]);
            break;
        }
        default: throw StorageError{3, "invalid entry operation"};
        }
        return 0;
    }

public:
    uint32_t new_array(int32_t size) {
        if (size < 0) throw StorageError{6, "System.OverflowException"};
        if (arrays_.size() >= 16384 || static_cast<size_t>(size) > 65536 - entries_)
            throw StorageError{7, "identity array limit"};
        entries_ += static_cast<size_t>(size);
        arrays_.emplace_back(static_cast<size_t>(size), 0);
        return static_cast<uint32_t>(arrays_.size());
    }

    uint32_t length(uint32_t id) const { return static_cast<uint32_t>(arrays_.at(id - 1).size()); }
    uint32_t& element(uint32_t id, int32_t index) {
        if (index < 0 || static_cast<uint32_t>(index) >= length(id))
            throw StorageError{6, "System.IndexOutOfRangeException"};
        return arrays_[id - 1][index];
    }

    uint32_t text(uint32_t id) { return get(id).label; }

    bool equal(uint32_t left, uint32_t right, const StringPool& strings, const Bytes& bytes) {
        if (left == right) return true;
        if (!left || !right) return false;
        const auto& a = get(left);
        const auto& b = get(right);
        if (a.role != b.role) return false;
        if (entry_type(type(a.role))) return encode(a, bytes) == encode(b, bytes);
        if (a.role == Role::Sid) return a.sid.compare(b.sid) == 0;
        return a.role == Role::Account && !compare_char_text(strings.text(a.label), strings.text(b.label), true);
    }

    uint32_t hash(uint32_t id, const StringPool& strings, const Bytes& bytes) {
        const auto& item = get(id);
        if (entry_type(type(item.role))) {
            const auto encoded = encode(item, bytes);
            uint32_t hash_value = 0;
            for (size_t i = 0; i < encoded.size(); ++i)
                hash_value ^= static_cast<uint32_t>(encoded[i]) << (8 * (i % 4));
            return hash_value;
        }
        if (item.role == Role::Sid) return item.sid.hash();
        return ordinal_string_hash(strings.text(item.label), true);
    }

    uint32_t invoke(const Call& call, uint32_t id, const Arguments& args, Kind first,
                    StringPool& strings, Bytes& bytes, const Plan& plan) {
        const auto op = static_cast<Op>(call.id);
        if (op == Op::Create) return create(call, args, strings, bytes);
        if (op == Op::Same || op == Op::Different) return equal(args[0], args[1], strings, bytes) == (op == Op::Same);
        if (op == Op::MaxData) return 65459;
        if (op == Op::FromBytes) return from_bytes(args[0], args[1], bytes, strings);
        auto& item = get(id);
        if (entry_type(type(item.role))) return entry_call(item, op, args, bytes, strings);
        if (item.role == Role::Collection) return collection(item, op, args, strings, bytes);
        switch (op) {
        case Op::Value: return item.label;
        case Op::Hash: return hash(id, strings, bytes);
        case Op::Target: {
            if (first != Kind::RuntimeType) return 0;
            const auto found = plan.types.find(args[0]);
            return found != plan.types.end() && target(found->second);
        }
        case Op::Size: return item.sid.size();
        case Op::Compare: return args[0] ? item.sid.compare(get(args[0]).sid) : 1u;
        case Op::SameSid: return equal(id, args[0], strings, bytes);
        case Op::Write: item.sid.write(bytes, args[0], args[1]); return 0;
        case Op::Inherited: return 0; // All supported public constructors create explicit rules.
        case Op::Subject: return item.rule.subject;
        case Op::Rights: return item.rule.rights;
        case Op::Inheritance: return item.rule.inheritance;
        case Op::Propagation: return item.rule.propagation;
        case Op::Mode: return item.rule.mode;
        default: throw StorageError{3, "invalid rule operation"};
        }
    }
};

}  // namespace novaclr::vm::typed::access_model
#endif
