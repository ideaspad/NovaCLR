#ifndef NOVACLR_VM_TYPED_JSON_NODE_H
#define NOVACLR_VM_TYPED_JSON_NODE_H

#include "vm/typed/json_document.h"
#include "vm/typed/json_node_bind.h"
#include "vm/typed/strings.h"

#include <deque>

namespace novaclr::vm::typed::json_tree {

using json_dom::Error;
using json_dom::invalid;
using Text = std::u16string;
using View = std::u16string_view;

struct Entry {
    Text key;
    uint32_t id = 0;
};

struct Item {
    uint32_t kind = 0; // JsonValueKind. A JSON null is represented by handle zero.
    uint32_t parent = 0;
    uint32_t options = 0; // 0 = absent, 1 = case sensitive, 2 = insensitive
    uint32_t source = 0;
    uint32_t scalar = 0;
    uint64_t bits = 0;
    Text text;
    std::vector<Entry> children;
    bool container() const { return kind == 1 || kind == 2; }
    uint32_t count() const { return static_cast<uint32_t>(children.size()); }
};

inline void quote(Text& out, View input) {
    constexpr auto hex = u"0123456789ABCDEF";
    out += '"';
    for (size_t i = 0; i < input.size(); ++i) {
        auto c = input[i];
        if (c >= 0xd800 && c <= 0xdbff &&
            (i + 1 == input.size() || input[i + 1] < 0xdc00 || input[i + 1] > 0xdfff)) c = 0xfffd;
        if (c >= 0xdc00 && c <= 0xdfff && (!i || input[i - 1] < 0xd800 || input[i - 1] > 0xdbff)) c = 0xfffd;
        switch (c) {
        case '\n': out += u"\\n"; break;
        case '\r': out += u"\\r"; break;
        case '\t': out += u"\\t"; break;
        case '\b': out += u"\\b"; break;
        case '\f': out += u"\\f"; break;
        case '\\': out += u"\\\\"; break;
        default:
            if (c < 32 || c > 126 || c == '"' || c == '\'' || c == '+' || c == '&' ||
                c == '<' || c == '>' || c == 96) {
                out += u"\\u";
                out += hex[c >> 12];
                out += hex[(c >> 8) & 15];
                out += hex[(c >> 4) & 15];
                out += hex[c & 15];
            } else out += c;
            break;
        }
        if (out.size() > 1048576) throw StorageError{7, "JSON node output limit"};
    }
    out += '"';
}

struct Format {
    bool indent = false;
    char16_t character = u' ';
    uint32_t width = 2;
    uint32_t number = 0;
#ifdef _WIN32
    View newline = u"\r\n";
#else
    View newline = u"\n";
#endif
};

class Pool {
    std::deque<Item> items_{Item{}};
    size_t text_budget_ = 4u * 1024u * 1024u;
    size_t entries_ = 0;

    void charge(size_t length) {
        if (length > text_budget_) throw StorageError{7, "JSON node text limit"};
        text_budget_ -= length;
    }

    static void depth(uint32_t level) {
        if (level > 128) throw StorageError{7, "JSON node depth limit"};
    }

    void attachable(uint32_t parent, uint32_t id) const {
        if (!id) return;
        if (items_.at(id).parent) invalid();
        uint32_t count = 0;
        for (auto p = parent; p; p = items_.at(p).parent) {
            if (p == id) invalid();
            depth(++count);
        }
    }

    void append(Text& out, uint32_t id, const Format& format, uint32_t level) const {
        depth(level);
        if (out.size() > 1048576) throw StorageError{7, "JSON node output limit"};
        if (!id) { out += u"null"; return; }
        const auto& item = items_.at(id);
        if (item.kind == 3) {
            // Guid and time values use the dedicated invariant writer paths.
            // A positive UTC offset retains its literal plus sign.
            if (item.scalar >= 16 && item.scalar <= 18) {
                out += '"';
                out += item.text;
                out += '"';
            } else quote(out, item.text);
            return;
        }
        if (!item.container()) {
            const bool special = item.text == u"NaN" || item.text == u"Infinity" || item.text == u"-Infinity";
            if (special && !(format.number & 6u)) throw Error{"System.ArgumentException"};
            if (special || (item.kind == 4 && item.scalar && (format.number & 2u))) quote(out, item.text);
            else out += item.text;
            return;
        }
        const auto line = [&](uint32_t n) {
            if (!format.indent) return;
            out.append(format.newline);
            out.append(n * format.width, format.character);
        };
        const bool obj = item.kind == 1;
        out += obj ? '{' : '[';
        bool first = true;
        for (const auto& pair : item.children) {
            if (!first) out += ',';
            first = false;
            line(level + 1);
            if (obj) {
                quote(out, pair.key);
                out += format.indent ? u": " : u":";
            }
            append(out, pair.id, format, level + 1);
        }
        if (!first) line(level);
        out += obj ? '}' : ']';
    }

public:
    uint32_t make(uint32_t kind, uint32_t opts, Text text = {}, uint32_t scalar = 0, uint64_t bits = 0) {
        if (items_.size() >= 65536) throw StorageError{7, "JSON node limit"};
        charge(text.size());
        items_.emplace_back();
        auto& item = items_.back();
        item.kind = kind;
        item.options = opts;
        item.text = std::move(text);
        item.scalar = scalar;
        item.bits = bits;
        return static_cast<uint32_t>(items_.size() - 1);
    }

    const Item& get(uint32_t id) const {
        if (!id) throw Error{"System.NullReferenceException"};
        return items_.at(id);
    }

    uint32_t root(uint32_t id) const {
        while (get(id).parent) id = get(id).parent;
        return id;
    }

    uint32_t options(uint32_t id) const {
        while (id && !get(id).options) id = get(id).parent;
        return id ? get(id).options : 0;
    }

    uint32_t index(uint32_t id, uint32_t child) const {
        const auto& parent = get(id);
        if (!parent.container()) invalid();
        for (uint32_t i = 0; i < parent.count(); ++i)
            if (parent.children[i].id == child) return i;
        return UINT32_MAX;
    }

    const Entry& at(uint32_t id, uint32_t position) const {
        const auto& parent = get(id);
        if (!parent.container()) invalid();
        if (position >= parent.count()) throw Error{"System.ArgumentOutOfRangeException", u"index"};
        return parent.children[position];
    }

    Text path(uint32_t id) const {
        std::vector<Text> keys;
        size_t total = 1;
        while (const auto parent = get(id).parent) {
            const auto pos = index(parent, id);
            if (get(parent).kind == 1) {
                const auto& key = at(parent, pos).key;
                const auto special = key.find_first_of(u". '/\"[]()\\\t\r\n\f\b");
                keys.push_back(special == Text::npos ? u"." + key : u"['" + key + u"']");
            } else {
                const auto number = std::to_string(pos);
                keys.push_back(u"[" + Text(number.begin(), number.end()) + u"]");
            }
            total += keys.back().size();
            if (total > 1048576) throw StorageError{7, "JSON node path limit"};
            id = parent;
        }
        Text result = u"$";
        for (auto it = keys.rbegin(); it != keys.rend(); ++it) result += *it;
        return result;
    }

    uint32_t find(uint32_t id, View key) const {
        const auto& obj = get(id);
        if (obj.kind != 1) invalid();
        const bool insensitive = options(id) == 2;
        for (uint32_t i = 0; i < obj.count(); ++i)
            if (!compare_char_text(obj.children[i].key, key, insensitive)) return i;
        return UINT32_MAX;
    }

    // Check ownership and cycles before publishing a child. A failed change
    // leaves both the existing entry and its parent links intact.
    void put(uint32_t id, uint32_t pos, Text key, uint32_t child, bool replace) {
        auto& item = items_.at(id);
        if (!item.container()) invalid();
        if (pos > item.count() || (replace && pos == item.count()))
            throw Error{"System.ArgumentOutOfRangeException", u"index"};
        if (item.kind == 1) {
            const auto old = find(id, key);
            if (old != UINT32_MAX && (!replace || old != pos)) throw Error{"System.ArgumentException", u"key"};
        }
        const auto previous = replace ? item.children[pos].id : 0;
        if (previous != child) attachable(id, child);
        charge(key.size());
        Entry entry{std::move(key), child};
        if (replace) item.children[pos] = std::move(entry);
        else {
            if (++entries_ > 131072) throw StorageError{7, "JSON entry limit"};
            item.children.insert(item.children.begin() + pos, std::move(entry));
        }
        if (previous) items_.at(previous).parent = 0;
        if (child) items_.at(child).parent = id;
    }

    void remove(uint32_t id, uint32_t pos, uint32_t count = 1) {
        auto& item = items_.at(id);
        if (!item.container()) invalid();
        if (pos > item.count() || count > item.count() - pos)
            throw Error{"System.ArgumentOutOfRangeException", u"index"};
        for (uint32_t i = pos; i < pos + count; ++i)
            if (const auto child = item.children[i].id) items_[child].parent = 0;
        item.children.erase(item.children.begin() + pos, item.children.begin() + pos + count);
    }

    uint32_t convert(const json_dom::Pool& dom, uint32_t source, uint32_t opts, uint32_t level = 0) {
        depth(level);
        const auto& src = dom.get(source);
        const auto kind = src.kind();
        if (kind == 7) return 0;
        const auto id = make(kind, opts);
        auto& item = items_[id];
        item.source = source;
        if (!item.container()) item.text = json_dom::utf16(kind == 3 ? src.string() : dom.raw(src));
        for (uint32_t pos = 0; pos < src.children.size(); ++pos) {
            const auto member = dom.at(source, pos);
            auto key = kind == 1 ? json_dom::utf16(dom.get(member).key()) : Text{};
            const auto child = convert(dom, member, opts, level + 1);
            charge(key.size());
            if (++entries_ > 131072) throw StorageError{7, "JSON entry limit"};
            item.children.push_back({std::move(key), child});
            if (child) items_[child].parent = id;
        }
        return id;
    }

    void check(const json_dom::Pool& dom, uint32_t id, bool access) {
        auto& item = items_.at(id);
        if (!item.source) return;
        dom.get(item.source);
        if (access && item.container()) {
            if (item.kind == 1) {
                const auto compare = [ignore = options(id) == 2](View a, View b) {
                    return compare_char_text(a, b, ignore) < 0;
                };
                std::set<View, decltype(compare)> seen(compare);
                for (const auto& pair : item.children)
                    if (!seen.insert(pair.key).second) throw Error{"System.ArgumentException", u"key"};
            }
            item.source = 0;
        }
    }

    uint32_t clone(uint32_t id, uint32_t level = 0) {
        if (!id) return 0;
        depth(level);
        const auto& src = get(id);
        const auto copy = make(src.kind, options(id), src.text, src.scalar, src.bits);
        for (const auto& entry : src.children) {
            const auto child = clone(entry.id, level + 1);
            put(copy, get(copy).count(), entry.key, child, false);
        }
        return copy;
    }

    Text serialize(uint32_t id, Format format = {}) const {
        Text result;
        append(result, id, format, 0);
        return result;
    }

    Text display(uint32_t id) const {
        const auto& item = get(id);
        return item.kind == 3 ? item.text : serialize(id, Format{true});
    }
};

}  // namespace novaclr::vm::typed::json_tree
#endif
