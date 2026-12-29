#ifndef NOVACLR_VM_TYPED_JSON_SERIALIZE_H
#define NOVACLR_VM_TYPED_JSON_SERIALIZE_H

#include "vm/typed/char_bind.h"
#include "vm/typed/json_serialize_bind.h"
#include "vm/typed/json_document.h"
#include "vm/typed/json_writer.h"

namespace novaclr::vm::typed::json_ser {

// Word boundaries depend on the next character for the final capital in
// an acronym. A punctuation mark resets the pending separator.
inline std::u16string convert(std::u16string_view name, uint32_t policy) {
    if (!policy || policy > 5) throw StorageError{3, "invalid JSON naming policy"};
    if (name.size() > 1048576) throw StorageError{7, "JSON name limit"};
    auto upper = [](char16_t c) { return char_value(CharOp::IsUpper, c) != 0; };
    auto lower = [](char16_t c) { return char_value(CharOp::IsLower, c) != 0; };
    auto space = [](char16_t c) { return char_value(CharOp::GetUnicodeCategory, c) == 11; };
    std::u16string output;
    if (policy == 1) {
        output.assign(name);
        if (name.empty() || !upper(name[0])) return output;
        for (size_t i = 0; i < name.size(); ++i) {
            if (i == 1 && !upper(name[i])) break;
            const bool last = i > 0 && i + 1 < name.size() && !upper(name[i + 1]);
            if (!last || space(name[i + 1])) output[i] = static_cast<char16_t>(char_case(name[i], false));
            if (last) break;
        }
        return output;
    }
    enum class Previous { Start, Capital, Word, Space };
    auto previous = Previous::Start;
    const bool caps = policy == 3 || policy == 5;
    const auto separator = policy <= 3 ? u'_' : u'-';
    for (size_t i = 0; i < name.size(); ++i) {
        const auto c = name[i];
        if (upper(c)) {
            if (previous == Previous::Space || previous == Previous::Word ||
                (previous == Previous::Capital && i + 1 < name.size() && lower(name[i + 1]))) output += separator;
            output += static_cast<char16_t>(char_case(c, caps));
            previous = Previous::Capital;
        } else if (lower(c) || char_value(CharOp::IsDigit, c)) {
            if (previous == Previous::Space) output += separator;
            output += static_cast<char16_t>(char_case(c, caps));
            previous = Previous::Word;
        } else if (space(c)) {
            if (previous != Previous::Start) previous = Previous::Space;
        } else {
            output += c;
            previous = Previous::Start;
        }
    }
    return output;
}

// Copy tokens through the writer to honor its current depth, validation
// mode and layout. Preserve the exact lexical form of JSON numbers.
inline void transfer(json_write::Pool& pool, uint32_t writer, const json_dom::Pool& doc, uint32_t id,
                     bool property, unsigned level = 0) {
    using Token = json_write::Op;
    if (level > 128) throw StorageError{7, "JSON transfer depth limit"};
    auto& output = pool.get(writer);
    const auto& settings = pool.configurations.at(output.config);
    const auto& item = doc.get(id);
    if (property) {
        const auto name = json_write::escape(json_dom::utf16(item.key()), false);
        output.append(Token::Name, settings, true, name, {}, pool.budget);
    }
    const auto kind = item.kind();
    if (kind == 1 || kind == 2) {
        const bool object = kind == 1;
        output.append(object ? Token::Object : Token::Array, settings, false, {}, {}, pool.budget);
        for (uint32_t i = 0; i < item.children.size(); ++i)
            transfer(pool, writer, doc, doc.at(id, i), object, level + 1);
        output.append(object ? Token::EndObject : Token::EndArray, settings, false, {}, {}, pool.budget);
        return;
    }
    std::string value;
    if (kind == 3) value = '"' + json_write::escape(json_dom::utf16(item.string()), false) + '"';
    else value = doc.raw(item);
    output.append(Token::String, settings, false, {}, std::move(value), pool.budget);
}

inline bool special(std::u16string_view number) {
    return number == u"NaN" || number == u"Infinity" || number == u"-Infinity";
}

}  // namespace novaclr::vm::typed::json_ser
#endif
