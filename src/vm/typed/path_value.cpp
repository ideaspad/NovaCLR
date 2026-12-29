#include "vm/typed/path_value.h"

#include <algorithm>
#include <array>

namespace novaclr::vm::typed {
namespace {

using Text = std::u16string_view;
enum class Op {
    BadPath, BadName, Full, Relative, Translate, Simple, Win32
};

bool view(Shape& s, bool write = false, uint8_t tag = 3) {
    return s.take({0x15, 0x11}) && s.runtime(write ? "Span`1" : "ReadOnlySpan`1") && s.take({1, tag});
}

}  // namespace

bool bind_path_value(const BindingRequest& request, Call& result) {
    if (request.instantiated) return false;
    constexpr Type text{Kind::String}, integer{Kind::I32}, span{Kind::ReadOnlyCharSpan};
    const auto bind = [&](Op op, Type output, std::vector<Type> args) {
        result = {{output, args, false}, {}, request.token, Builtin::PathValue, static_cast<uint32_t>(op)};
        return true;
    };
    const auto name = request.name;
    if (request.runtime_owner("FileSystemName", "System.IO.Enumeration")) {
        if (name == "TranslateWin32Expression")
            return request.shape.end({0, 1, 14, 14}) && bind(Op::Translate, text, {text});
        if (name != "MatchesSimpleExpression" && name != "MatchesWin32Expression") return false;
        auto s = request.shape;
        return s.take({0, 3, 2}) && view(s) && view(s) && s.end({2}) &&
               bind(name == "MatchesSimpleExpression" ? Op::Simple : Op::Win32, integer, {span, span, integer});
    }
    if (!request.runtime_owner("Path", "System.IO")) return false;
    if (name == "GetFullPath" || name == "GetRelativePath") {
        if (name == "GetFullPath" && request.shape.end({0, 1, 14, 14})) return bind(Op::Full, text, {text});
        return request.shape.end({0, 2, 14, 14, 14}) &&
               bind(name == "GetFullPath" ? Op::Full : Op::Relative, text, {text, text});
    }
    if (name == "GetInvalidFileNameChars" || name == "GetInvalidPathChars")
        return request.shape.end({0, 0, 0x1d, 3}) &&
               bind(name == "GetInvalidPathChars" ? Op::BadPath : Op::BadName, {Kind::CharArray}, {});
    return false;
}

namespace {
#if defined(_WIN32)
constexpr bool windows = true;
#else
constexpr bool windows = false;
#endif
constexpr char16_t slash = windows ? u'\\' : u'/';

bool sep(char16_t c) { return c == u'/' || (windows && c == u'\\'); }
bool ends(Text s) { return !s.empty() && sep(s.back()); }
bool drive(Text s) {
    return windows && s.size() >= 2 && s[1] == ':' &&
           ((s[0] >= 'A' && s[0] <= 'Z') || (s[0] >= 'a' && s[0] <= 'z'));
}
bool rooted(Text s) { return (!s.empty() && sep(s[0])) || drive(s); }
bool qualified(Text s) {
    if (!windows) return rooted(s);
    if (s.size() < 2) return false;
    if (sep(s[0])) return sep(s[1]) || s[1] == '?';
    return drive(s) && s.size() > 2 && sep(s[2]);
}

size_t root_length(Text s) {
    if (s.empty()) return 0;
    if (!windows) return sep(s[0]) ? 1 : 0;
    if (!sep(s[0])) return drive(s) ? (s.size() > 2 && sep(s[2]) ? 3 : 2) : 0;
    const bool unc = s.size() >= 2 && sep(s[1]);
    const bool device = s.size() >= 4 && sep(s[3]) &&
        ((unc && (s[2] == '?' || s[2] == '.')) ||
         (s[0] == '\\' && s[1] == '?' && s[2] == '?' && s[3] == '\\'));
    const bool device_unc = device && s.size() >= 8 && s.substr(4, 3) == u"UNC" && sep(s[7]);
    if (device && !device_unc) {
        size_t i = 4;
        while (i < s.size() && !sep(s[i])) ++i;
        return i > 4 && i < s.size() ? i + 1 : i;
    }
    if (!unc && !device_unc) return 1;
    // UNC roots end immediately after the share, before its trailing slash.
    size_t i = device_unc ? 8 : 2;
    unsigned sections = 2;
    while (i < s.size() && (!sep(s[i]) || --sections != 0)) ++i;
    return i;
}

bool empty_path(Text input) {
    return input.empty() || (windows && input.find_first_not_of(u' ') == Text::npos);
}

std::u16string separators(Text input) {
    if (!windows) return std::u16string(input);
    std::u16string text;
    text.reserve(input.size());
    for (const auto c : input) {
        if (!sep(c)) text.push_back(c);
        else if (text.size() < 2 || text.back() != slash) text.push_back(slash);
    }
    return text;
}

bool same_path(Text a, Text b) { return compare_char_text(a, b, windows) == 0; }

uint32_t translate_pattern(StringPool& strings, const PathPart& pattern) {
    const auto p = pattern.text;
    if (p.empty() || p == u"*.*") return strings.create(u"*");
    std::u16string translated(p);
    for (size_t i = 0; i < p.size(); ++i) {
        if (p[i] == '?') translated[i] = '>';
        if (p[i] != '.') continue;
        if (i + 1 == p.size() && i && p[i - 1] == '*') {
            translated[i - 1] = '<';
            translated.pop_back();
        } else if (i + 1 < p.size() && (p[i + 1] == '*' || p[i + 1] == '?')) {
            translated[i] = '"';
        }
    }
    return p == translated ? pattern.id : strings.create(translated);
}

// Each position denotes the length of a name prefix matched by the tokens
// consumed so far. A single row bounds memory and avoids recursive backtracking.
bool match_pattern(Text pattern, Text name, bool fold, bool dos) {
    if (pattern.empty() || name.empty()) return false;
    const auto special = dos ? u"*?<>\"" : u"*?";
    if (pattern.front() == '*' && pattern.find_first_of(special, 1) == Text::npos) {
        pattern.remove_prefix(1);
        return pattern.size() <= name.size() &&
               compare_char_text(pattern, name.substr(name.size() - pattern.size()), fold) == 0;
    }
    if (pattern.find_first_of(special) == Text::npos && pattern.find(u'\\') == Text::npos)
        return compare_char_text(pattern, name, fold) == 0;
    if (pattern.size() > (64u * 1024 * 1024) / name.size())
        throw StorageError{7, "file name matching work limit"};
    const auto last_dot = name.find_last_of(u'.');
    std::vector<uint8_t> matched(name.size() + 1);
    matched[0] = 1;
    for (size_t i = 0; i < pattern.size(); ++i) {
        auto token = pattern[i];
        if (token == '*' || (dos && token == '<')) {
            bool running = false, original = matched[0] != 0;
            for (size_t j = 0; j < name.size(); ++j) {
                const bool reached = running || original;
                original = matched[j + 1] != 0;
                // DOS_STAR can end on the last dot but cannot continue past it.
                running = reached && (token == '*' || j != last_dot);
                matched[j + 1] = original || reached;
            }
            continue;
        }
        const bool dos_question = dos && token == '>';
        const bool dos_dot = dos && token == '"';
        const bool escaped = token == '\\';
        if (escaped && ++i == pattern.size()) return matched.back() || matched[name.size() - 1];
        if (escaped) token = pattern[i];
        for (size_t j = name.size(); j > 0; --j) {
            const bool skip = (dos_question || dos_dot) && j == name.size();
            const bool skip_dot = dos_question && j < name.size() && name[j] == '.';
            bool consume = false;
            if (matched[j - 1]) {
                if (dos_question) consume = name[j - 1] != '.' || i + 1 == pattern.size();
                else if (dos_dot) consume = name[j - 1] == '.';
                else consume = token == '?' || token == name[j - 1] ||
                    (fold && compare_char_text(Text(&token, 1), name.substr(j - 1, 1), true) == 0);
            }
            matched[j] = consume || (matched[j] && (skip || skip_dot));
        }
        matched[0] = matched[0] && dos_question && name.front() == '.';
    }
    return matched.back() != 0;
}

// Only resolve names with a deterministic root. The embedded VM has no
// process working directory, per-drive current directory or filesystem.
std::u16string absolute(Text path) {
    if (empty_path(path) || path.find(char16_t{}) != Text::npos) throw NullPathArgument{u"path", true};
    if (!qualified(path)) throw StorageError{5, "path requires current directory"};
    if constexpr (windows) {
        if (path.substr(0, 4) == u"\\\\?\\" || path.substr(0, 4) == u"\\??\\")
            return std::u16string(path);
    }
    const auto clean = separators(path);
    const auto root = root_length(clean);
    std::u16string result(clean, 0, root);
    for (size_t i = root; i < clean.size();) {
        const auto boundary = clean.find(slash, i);
        auto part = Text(clean).substr(i, boundary - i);
        i += part.size() + 1;
        if (part.empty() || part == u".") continue;
        if (part == u"..") {
            if (result.size() > root) result.resize((std::max)(root, result.rfind(slash)));
            continue;
        }
        if constexpr (windows) {
            if (boundary == Text::npos) {
                while (!part.empty() && (part.back() == '.' || part.back() == ' ')) part.remove_suffix(1);
            } else if (part.size() > 1 && part.back() == '.' && part[part.size() - 2] != '.') {
                part.remove_suffix(1);
            }
        }
        if (!ends(result)) result.push_back(slash);
        result.append(part);
    }
    if (ends(clean) && !ends(result)) result.push_back(slash);
    return result;
}

uint32_t full_path(StringPool& strings, const std::vector<PathPart>& parts) {
    const auto path = parts[0].text;
    if (!parts[0].id) throw NullPathArgument{u"path"};
    if (parts.size() == 1) return strings.create(absolute(path));
    const auto base = parts[1].text;
    if (!parts[1].id) throw NullPathArgument{u"basePath"};
    if (!qualified(base)) throw NullPathArgument{u"basePath", true};
    if (path.find(char16_t{}) != Text::npos || base.find(char16_t{}) != Text::npos)
        throw NullPathArgument{{}, true};
    if (qualified(path)) return strings.create(absolute(path));
    if (empty_path(path)) return parts[1].id;
    if constexpr (windows) {
        if (base.size() >= 4 && sep(base[0]) && (base[2] == '?' || base[2] == '.') && sep(base[3]))
            throw StorageError{5, "device base path"};
    }
    auto prefix = base;
    auto tail = path;
    if (drive(path)) {
        if (!same_path(base.substr(0, 2), path.substr(0, 2))) prefix = path.substr(0, 2);
        tail.remove_prefix(2);
    } else if (sep(path.front())) {
        prefix = base.substr(0, root_length(base));
        tail.remove_prefix(1);
    }
    std::u16string joined(prefix);
    if (!ends(joined) && (!tail.empty() || joined.size() == 2)) joined.push_back(slash);
    joined.append(tail);
    return strings.create(absolute(joined));
}

Text component(Text& remaining) {
    const auto part = remaining.substr(0, remaining.find(slash));
    remaining.remove_prefix(part.size());
    if (!remaining.empty()) remaining.remove_prefix(1);
    return part;
}

uint32_t relative_path(StringPool& strings, const std::vector<PathPart>& parts) {
    if (!parts[0].id) throw NullPathArgument{u"relativeTo"};
    if (empty_path(parts[0].text)) throw NullPathArgument{u"relativeTo", true};
    if (!parts[1].id) throw NullPathArgument{u"path"};
    if (empty_path(parts[1].text)) throw NullPathArgument{u"path", true};
    const auto from = absolute(parts[0].text);
    const auto to = absolute(parts[1].text);
    const auto root = root_length(from);
    if (!same_path(Text(from).substr(0, root), Text(to).substr(0, root_length(to))))
        return strings.create(to);
    auto a = Text(from).substr(root), b = Text(to).substr(root);
    if (!a.empty() && sep(a.front())) a.remove_prefix(1);
    if (!b.empty() && sep(b.front())) b.remove_prefix(1);
    while (!a.empty() && !b.empty()) {
        auto left = a, right = b;
        if (!same_path(component(left), component(right))) break;
        a = left;
        b = right;
    }
    if (a.empty() && b.empty()) return strings.create(u".");
    std::u16string result;
    while (!a.empty()) {
        component(a);
        if (!result.empty()) result.push_back(slash);
        result.append(u"..");
    }
    if (!result.empty() && !b.empty()) result.push_back(slash);
    result.append(b);
    return strings.create(result);
}
}  // namespace

bool bind_path_field(const Module& module, uint32_t token, Call& result) {
    const auto row = token & 0xffffffu;
    const auto& tables = module.tables;
    if ((token >> 24) != 10 || !row || row > tables.count(10)) return false;
    const auto parent = tables.get(10, row, 0);
    if ((parent & 7u) != 1 || !runtime_type(module, parent >> 3, "Path", "System.IO") ||
        !Shape(module, tables.blob(tables.get(10, row, 2))).end({6, 3})) return false;
    const auto name = tables.string(tables.get(10, row, 1));
    char16_t value;
    if (name == "DirectorySeparatorChar") value = slash;
    else if (name == "AltDirectorySeparatorChar") value = '/';
    else if (name == "PathSeparator") value = windows ? ';' : ':';
    else if (name == "VolumeSeparatorChar") value = windows ? ':' : '/';
    else return false;
    result = {{{Kind::I32}, {}, false}, {}, token, Builtin::PathValue, value};
    return true;
}

PathResult path_value(const Call& call, const std::vector<PathPart>& parts, StringPool& strings) {
    const auto op = static_cast<Op>(call.id);
    if (op == Op::Translate) return {translate_pattern(strings, parts[0])};
    if (op == Op::Simple || op == Op::Win32)
        return {match_pattern(parts[0].text, parts[1].text, parts[2].id != 0, op == Op::Win32)};
    if (op == Op::BadName || op == Op::BadPath) {
        std::u16string chars;
        if (windows) {
            chars = op == Op::BadName ? u"\"<>|" : u"|";
            for (char16_t i = 0; i < 32; ++i) chars.push_back(i);
            if (op == Op::BadName) chars.append(u":*?\\/");
        } else {
            chars.push_back(0);
            if (op == Op::BadName) chars.push_back('/');
        }
        return {strings.create(chars)};
    }
    if (op == Op::Full) return {full_path(strings, parts)};
    if (op == Op::Relative) return {relative_path(strings, parts)};
    throw StorageError{5, "unsupported native path operation"};
}

}  // namespace novaclr::vm::typed
