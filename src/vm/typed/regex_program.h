#ifndef NOVACLR_VM_TYPED_REGEX_PROGRAM_H
#define NOVACLR_VM_TYPED_REGEX_PROGRAM_H

#include "vm/typed/char_bind.h"
#include "vm/typed/storage.h"

#include <algorithm>
#include <chrono>
#include <string>
#include <vector>

namespace novaclr::vm::typed::regex_bcl {

using Text = std::u16string;
using View = std::u16string_view;
constexpr uint32_t no_index = UINT32_MAX;
constexpr uint64_t infinite_ticks = UINT64_MAX - 9999u;
constexpr uint32_t ignore_case = 1, multiline = 2, explicit_capture = 4, singleline = 16, blank = 32;

[[noreturn]] inline void unsupported_pattern() {
    throw StorageError{5, "unsupported regular expression syntax or option"};
}
[[noreturn]] inline void exhausted() { throw StorageError{7, "regular expression budget exhausted"}; }
[[noreturn]] inline void argument() { throw StorageError{6, "System.ArgumentException"}; }
[[noreturn]] inline void range_error() { throw StorageError{6, "System.ArgumentOutOfRangeException"}; }
inline bool digit(char16_t c) { return c >= '0' && c <= '9'; }
inline bool letter(char16_t c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
inline bool identifier(char16_t c) { return letter(c) || digit(c) || c == '_'; }
inline bool space(char16_t c) { return c == ' ' || c == '\f' || c == '\t' || c == '\r' || c == '\n'; }
inline bool word(char16_t c) {
    const int32_t category = char_value(CharOp::GetUnicodeCategory, c);
    // Lu, Ll, Lt, Lm, Lo, Mn, Nd, Pc.
    return category <= 5 || category == 8 || category == 18;
}
inline bool boundary_word(char16_t c) { return word(c) || c == 0x200c || c == 0x200d; }
inline Text decimal(uint32_t value) {
    Text digits;
    do {
        digits.push_back(static_cast<char16_t>('0' + value % 10));
        value /= 10;
    } while (value);
    std::reverse(digits.begin(), digits.end());
    return digits;
}

inline char16_t read_escape(View input, size_t& at) {
    if (at >= input.size()) unsupported_pattern();
    const auto c = input[at++];
    switch (c) {
    case 'n': return '\n';
    case 'r': return '\r';
    case 't': return '\t';
    case 'f': return '\f';
    case 'b': return '\b';
    case 'a': return '\a';
    case 'e': return 0x1b;
    case 'v': return '\v';
    case 'x': case 'u': {
        const int count = c == 'x' ? 2 : 4;
        uint32_t n = 0;
        for (int i = 0; i < count; ++i) {
            if (at >= input.size()) unsupported_pattern();
            const auto unit = input[at++];
            const auto lower = unit | 0x20;
            if (!digit(unit) && (lower < 'a' || lower > 'f')) unsupported_pattern();
            n = n * 16 + (digit(unit) ? unit - '0' : lower - 'a' + 10);
        }
        return static_cast<char16_t>(n);
    }
    case 'c': {
        if (at >= input.size()) unsupported_pattern();
        auto unit = input[at++];
        if (unit >= 'a' && unit <= 'z') unit -= 32;
        if (unit < '@' || unit > '_') unsupported_pattern();
        return static_cast<char16_t>(unit - '@');
    }
    default:
        if (c >= '0' && c <= '7') {
            uint32_t n = c - '0';
            for (int i = 1; i < 3 && at < input.size() && input[at] >= '0' && input[at] <= '7'; ++i)
                n = n * 8 + (input[at++] - '0');
            return static_cast<char16_t>(n & 255u);
        }
        if (word(c)) unsupported_pattern();
        return c;
    }
}

inline Text escape(View input, bool unescape) {
    if (input.size() > 32768) exhausted();
    Text out;
    for (size_t i = 0; i < input.size();) {
        const auto c = input[i++];
        if (unescape) {
            if (c != '\\') out.push_back(c);
            else if (i < input.size()) out.push_back(read_escape(input, i));
        } else {
            if (space(c) || View(u"\\#$()*+.?[^{|").find(c) != View::npos) out.push_back('\\');
            out.push_back(c == '\t' ? u't' : c == '\n' ? u'n' : c == '\f' ? u'f' : c == '\r' ? u'r' : c);
        }
    }
    return out;
}

struct Test {
    char16_t tag = 0, lo = 0, hi = 0;
    bool accepts(char16_t c, bool fold) const {
        switch (tag) {
        case 's': case 'S': return (char_value(CharOp::IsWhiteSpace, c) != 0) == (tag == 's');
        case 'd': case 'D': return (char_value(CharOp::IsDigit, c) != 0) == (tag == 'd');
        case 'w': case 'W': return word(c) == (tag == 'w');
        case '.': return c != '\n';
        default:
            if (c >= lo && c <= hi) return true;
            return fold && letter(c) && (c ^ 32) >= lo && (c ^ 32) <= hi;
        }
    }
};

struct Predicate {
    bool inverse = false;
    std::vector<Test> tests;
};

enum class Code { Accept, Split, Unit, Open, Close, Bol, Eol, Start, End, BeforeFinalLf, Boundary, NonBoundary };
struct Instruction {
    Code code;
    uint32_t next = 0, arg = 0;
};

struct Program {
    uint32_t options = 0;
    uint64_t timeout = infinite_ticks;
    std::vector<Predicate> predicates;
    std::vector<Instruction> code;
    std::vector<Text> groups{u"0"};
    bool named = false;
    uint32_t start = 0;
    uint32_t number(View name) const {
        if (name.empty()) return no_index;
        if (!named) {
            uint32_t index = 0;
            for (auto c : name) {
                if (!digit(c) || index > groups.size()) return no_index;
                index = index * 10 + (c - '0');
            }
            return index < groups.size() ? index : no_index;
        }
        for (uint32_t i = 0; i < groups.size(); ++i) if (groups[i] == name) return i;
        return no_index;
    }
};

class Compiler {
    enum class Form { One, Sequence, Choice, CaptureGroup, Repeat };
    struct Node {
        Form form;
        std::vector<uint32_t> parts{};
        Code code = Code::Accept;
        uint32_t arg = 0;
        bool nullable = false;
        uint32_t minimum = 0, maximum = 0;
        bool lazy = false;
    };

    View pattern_;
    size_t at_ = 0;
    Program plan_;
    std::vector<Node> nodes_;
    std::vector<Text> labels_{u"0"};
    std::vector<uint32_t> numbers_{0};

    bool take(char16_t c) {
        if (at_ >= pattern_.size() || pattern_[at_] != c) return false;
        ++at_;
        return true;
    }
    void skip() {
        if (!(plan_.options & blank)) return;
        while (at_ < pattern_.size()) {
            if (space(pattern_[at_])) ++at_;
            else if (take('#')) {
                while (at_ < pattern_.size() && pattern_[at_] != '\n') ++at_;
            } else break;
        }
    }
    uint32_t node(Node item) {
        if (nodes_.size() >= 2048) exhausted();
        nodes_.push_back(std::move(item));
        return static_cast<uint32_t>(nodes_.size() - 1);
    }
    uint32_t assertion(Code code) { return node({Form::One, {}, code, 0, true}); }
    uint32_t predicate(Predicate set) {
        plan_.predicates.push_back(std::move(set));
        return node({Form::One, {}, Code::Unit, static_cast<uint32_t>(plan_.predicates.size() - 1)});
    }
    Test test() {
        if (at_ >= pattern_.size()) unsupported_pattern();
        auto value = pattern_[at_++];
        if (value == '\\') {
            if (at_ >= pattern_.size()) unsupported_pattern();
            if (View(u"wWdDsS").find(pattern_[at_]) != View::npos) return {pattern_[at_++]};
            value = read_escape(pattern_, at_);
        }
        if ((plan_.options & ignore_case) && value >= 128) unsupported_pattern();
        return {0, value, value};
    }
    uint32_t character_class() {
        Predicate set;
        set.inverse = take('^');
        while (set.tests.empty() || !take(']')) {
            auto item = test();
            if (at_ + 1 < pattern_.size() && pattern_[at_] == '-' && pattern_[at_ + 1] != ']') {
                ++at_;
                if (pattern_[at_] == '[') unsupported_pattern();
                const auto end = test();
                if (end.tag || item.tag || end.lo < item.lo) unsupported_pattern();
                item.hi = end.lo;
            }
            set.tests.push_back(item);
        }
        return predicate(std::move(set));
    }
    uint32_t atom(uint32_t depth) {
        if (take('(')) {
            bool capture = !(plan_.options & explicit_capture);
            Text label;
            if (take('?')) {
                if (take(':')) capture = false;
                else if (take('<')) {
                    if (at_ >= pattern_.size() || digit(pattern_[at_])) unsupported_pattern();
                    while (at_ < pattern_.size() && identifier(pattern_[at_])) label += pattern_[at_++];
                    if (label.empty() || !take('>')) unsupported_pattern();
                    if (std::find(labels_.begin(), labels_.end(), label) != labels_.end()) unsupported_pattern();
                    plan_.named = capture = true;
                } else unsupported_pattern();
            }
            const auto index = static_cast<uint32_t>(labels_.size());
            if (capture) {
                if (index >= 64) exhausted();
                labels_.push_back(std::move(label));
            }
            const auto child = expression(depth + 1);
            if (!take(')')) unsupported_pattern();
            if (!capture) return child;
            return node({Form::CaptureGroup, {child}, Code::Open, index, nodes_[child].nullable});
        }
        if (take('[')) return character_class();
        if (take('.')) {
            if (plan_.options & singleline) return predicate({false, {{0, 0, 0xffff}}});
            return predicate({false, {{'.'}}});
        }
        if (take('^')) return assertion((plan_.options & multiline) ? Code::Bol : Code::Start);
        if (take('$')) return assertion((plan_.options & multiline) ? Code::Eol : Code::BeforeFinalLf);
        if (take('*') || take('+') || take('?') || take('{')) unsupported_pattern();
        if (take('\\')) {
            if (take('A')) return assertion(Code::Start);
            if (take('Z')) return assertion(Code::BeforeFinalLf);
            if (take('z')) return assertion(Code::End);
            if (take('b')) return assertion(Code::Boundary);
            if (take('B')) return assertion(Code::NonBoundary);
            if (at_ < pattern_.size() && digit(pattern_[at_]) && pattern_[at_] != '0') unsupported_pattern();
            --at_;
        }
        return predicate({false, {test()}});
    }
    uint32_t number() {
        if (at_ >= pattern_.size() || !digit(pattern_[at_])) unsupported_pattern();
        uint32_t count = 0;
        while (at_ < pattern_.size() && digit(pattern_[at_])) {
            count = count * 10 + (pattern_[at_++] - '0');
            if (count > 1024) exhausted();
        }
        return count;
    }
    uint32_t term(uint32_t depth) {
        const auto part = atom(depth);
        skip();
        Node item{Form::Repeat, {part}};
        if (take('+')) { item.minimum = 1; item.maximum = no_index; }
        else if (take('*')) item.maximum = no_index;
        else if (take('?')) item.maximum = 1;
        else if (take('{')) {
            item.minimum = number();
            item.maximum = item.minimum;
            if (take(',')) item.maximum = at_ < pattern_.size() && digit(pattern_[at_]) ? number() : no_index;
            if (item.minimum > item.maximum || !take('}')) unsupported_pattern();
        } else return part;
        if (nodes_[part].nullable && item.maximum > 1) unsupported_pattern();
        skip();
        item.lazy = take('?');
        item.nullable = !item.minimum || nodes_[part].nullable;
        return node(std::move(item));
    }
    uint32_t expression(uint32_t depth) {
        if (depth > 32) exhausted();
        Node choices{Form::Choice};
        do {
            Node sequence{Form::Sequence};
            sequence.nullable = true;
            skip();
            while (at_ < pattern_.size() && pattern_[at_] != '|' && pattern_[at_] != ')') {
                const auto id = term(depth);
                sequence.parts.push_back(id);
                sequence.nullable = sequence.nullable && nodes_[id].nullable;
                skip();
            }
            choices.nullable = choices.nullable || sequence.nullable;
            choices.parts.push_back(node(std::move(sequence)));
        } while (take('|'));
        return node(std::move(choices));
    }
    uint32_t emit(Instruction ins) {
        if (plan_.code.size() >= 4096) exhausted();
        plan_.code.push_back(ins);
        return static_cast<uint32_t>(plan_.code.size() - 1);
    }
    uint32_t build(uint32_t id, uint32_t next) {
        const auto& item = nodes_[id];
        switch (item.form) {
        case Form::One: return emit({item.code, next, item.arg});
        case Form::Sequence:
            for (auto it = item.parts.rbegin(); it != item.parts.rend(); ++it) next = build(*it, next);
            return next;
        case Form::Choice: {
            auto head = build(item.parts.back(), next);
            for (size_t i = item.parts.size() - 1; i != 0; --i) {
                const auto branch = build(item.parts[i - 1], next);
                head = emit({Code::Split, branch, head});
            }
            return head;
        }
        case Form::CaptureGroup: {
            const auto slot = numbers_.at(item.arg);
            const auto close = emit({Code::Close, next, slot});
            const auto begin = build(item.parts.front(), close);
            return emit({Code::Open, begin, slot});
        }
        case Form::Repeat: {
            const auto child = item.parts.front();
            if (item.maximum == no_index) {
                const auto loop = emit({Code::Split});
                const auto body = build(child, loop);
                plan_.code[loop] = {Code::Split, item.lazy ? next : body, item.lazy ? body : next};
                next = loop;
            } else {
                const auto exit = next;
                for (uint32_t i = item.minimum; i < item.maximum; ++i) {
                    const auto body = build(child, next);
                    next = emit({Code::Split, item.lazy ? exit : body, item.lazy ? body : exit});
                }
            }
            for (uint32_t i = 0; i < item.minimum; ++i) next = build(child, next);
            return next;
        }
        }
        unsupported_pattern();
    }

public:
    Program compile(View pattern, uint32_t options, uint64_t timeout) {
        if (options & ~0x77fu) range_error();
        if (options & (64u | 256u | 1024u)) unsupported_pattern();
        if (timeout != infinite_ticks && (!timeout || timeout > 21474836460000ull)) range_error();
        if (pattern.size() > 1024) exhausted();
        pattern_ = pattern;
        plan_.options = options;
        plan_.timeout = timeout;
        const auto root = expression(0);
        if (at_ != pattern.size()) unsupported_pattern();
        numbers_.resize(labels_.size());
        for (bool named : {false, true}) {
            for (size_t i = 1; i < labels_.size(); ++i) {
                if ((!labels_[i].empty()) != named) continue;
                numbers_[i] = static_cast<uint32_t>(plan_.groups.size());
                plan_.groups.push_back(named ? labels_[i] : decimal(numbers_[i]));
            }
        }
        plan_.start = build(root, emit({Code::Accept}));
        return std::move(plan_);
    }
};

struct Slice {
    uint32_t index = 0;
    uint32_t length = 0;
    View view(View input) const { return input.substr(index, length); }
};
using History = std::vector<Slice>;
struct Hit {
    std::vector<History> slots;
    Slice whole() const { return slots.front().front(); }
};

// No backreferences or capture-sensitive assertions. Reaching the same
// instruction at the same offset through a lower-priority path cannot alter
// whether the suffix matches. Each pair needs only its first visit.
// A cursor resumes with a fresh span view, while independent searches
// share only visitation storage and an invocation-wide transition cap.
struct SearchScratch {
    std::vector<uint32_t> visited;
    uint32_t generation = 0;
    uint32_t ticks = 0;
};

class Search {
    struct Branch { uint32_t pc, pos; size_t journal; };
    struct Event { uint32_t slot, pos; bool open; };
    const Program& plan_;
    View input_;
    uint32_t begin_, end_, cursor_;
    SearchScratch local_;
    SearchScratch& scratch_;
    std::chrono::steady_clock::time_point started_{};

    void step() {
        if (++scratch_.ticks > 4 * 1024 * 1024) exhausted();
        if (!(scratch_.ticks & 1023u) && plan_.timeout != infinite_ticks) {
            const auto elapsed = std::chrono::steady_clock::now() - started_;
            const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count();
            if (ns >= 0 && static_cast<uint64_t>(ns) >= plan_.timeout * 100u)
                throw StorageError{6, "System.Text.RegularExpressions.RegexMatchTimeoutException"};
        }
    }
    bool accepts(uint32_t id, char16_t c) {
        const auto& set = plan_.predicates.at(id);
        for (const auto test : set.tests) {
            step();
            if (test.accepts(c, (plan_.options & ignore_case) != 0)) return !set.inverse;
        }
        return set.inverse;
    }

public:
    Search(const Program& plan, View input, uint32_t begin, uint32_t end, uint32_t from,
           SearchScratch* scratch = nullptr)
        : plan_(plan), input_(input), begin_(begin), end_(end), cursor_(from),
          scratch_(scratch ? *scratch : local_) {
        if (from < begin || from > end || end > input.size()) range_error();
        if (input.size() > 32768) exhausted();
        if ((plan.options & ignore_case) && std::any_of(input.begin(), input.end(),
                [](char16_t c) { return c >= 128; })) unsupported_pattern();
        const auto cells = (end - begin + 1) * plan.code.size();
        if (cells > 2 * 1024 * 1024) exhausted();
        if (scratch_.visited.size() < cells) scratch_.visited.resize(cells);
    }
    bool next(Hit& hit) {
        if (cursor_ > end_) return false;
        if (plan_.timeout != infinite_ticks) started_ = std::chrono::steady_clock::now();
        ++scratch_.generation;
        std::vector<Event> events;
        std::vector<Branch> alternatives;
        for (uint32_t start = cursor_; start <= end_; ++start) {
            events.clear();
            uint32_t pc = plan_.start, pos = start;
            for (;;) {
                step();
                auto& mark = scratch_.visited.at((pos - begin_) * plan_.code.size() + pc);
                if (mark != scratch_.generation) {
                    mark = scratch_.generation;
                    const auto ins = plan_.code.at(pc);
                    bool ok = true;
                    switch (ins.code) {
                    case Code::Accept: {
                        hit.slots.clear();
                        hit.slots.resize(plan_.groups.size());
                        hit.slots[0].push_back({start, pos - start});
                        uint32_t starts[64]{};
                        for (const auto event : events) {
                            if (event.open) starts[event.slot] = event.pos;
                            else hit.slots.at(event.slot).push_back({starts[event.slot], event.pos - starts[event.slot]});
                        }
                        cursor_ = pos + (start == pos ? 1u : 0u);
                        return true;
                    }
                    case Code::Split:
                        if (alternatives.size() >= 65536) exhausted();
                        alternatives.push_back({ins.arg, pos, events.size()});
                        break;
                    case Code::Unit:
                        ok = pos < end_ && accepts(ins.arg, input_[pos]);
                        if (ok) ++pos;
                        break;
                    case Code::Open: case Code::Close:
                        if (events.size() >= 65536) exhausted();
                        events.push_back({ins.arg, pos, ins.code == Code::Open});
                        break;
                    case Code::Start: ok = pos == begin_; break;
                    case Code::End: ok = pos == end_; break;
                    case Code::Bol: ok = pos == begin_ || input_[pos - 1] == '\n'; break;
                    case Code::Eol: ok = pos == end_ || input_[pos] == '\n'; break;
                    case Code::BeforeFinalLf:
                        ok = pos == end_ || (pos + 1 == end_ && input_[pos] == '\n');
                        break;
                    case Code::Boundary: case Code::NonBoundary: {
                        const bool left = pos > begin_ && boundary_word(input_[pos - 1]);
                        const bool right = pos < end_ && boundary_word(input_[pos]);
                        ok = (left != right) == (ins.code == Code::Boundary);
                        break;
                    }
                    }
                    if (ok) { pc = ins.next; continue; }
                }
                if (alternatives.empty()) break;
                const auto retry = alternatives.back();
                alternatives.pop_back();
                pc = retry.pc;
                pos = retry.pos;
                events.resize(retry.journal);
            }
        }
        cursor_ = end_ + 1;
        return false;
    }
};

inline void append(Text& dest, View part) {
    if (part.size() > 1024 * 1024 - dest.size()) exhausted();
    dest.append(part);
}

// Keep unresolved group names as literal text. A valid group with no
// participating capture is replaced with the empty string.
inline void expand(Text& dest, View replacement, View input, const Program& plan, const Hit& match) {
    const auto whole = match.whole();
    const auto tail = whole.index + whole.length;
    for (size_t i = 0; i < replacement.size();) {
        if (dest.size() >= 1024 * 1024) exhausted();
        const auto c = replacement[i++];
        if (c != '$' || i == replacement.size()) { dest += c; continue; }
        uint32_t slot = no_index;
        const auto offset = i;
        switch (replacement[i++]) {
        case '$': dest += '$'; continue;
        case '&': slot = 0; break;
        case 0x60: append(dest, input.substr(0, whole.index)); continue;
        case '\'': append(dest, input.substr(tail)); continue;
        case '_': append(dest, input); continue;
        case '+': slot = static_cast<uint32_t>(match.slots.size() - 1); break;
        default: {
            const bool braced = replacement[offset] == '{';
            if (!braced) --i;
            const auto start = i;
            if (i < replacement.size() && digit(replacement[i])) {
                slot = 0;
                while (i < replacement.size() && digit(replacement[i])) {
                    if (slot > 214748364u || (slot == 214748364u && replacement[i] > '7')) unsupported_pattern();
                    slot = slot * 10 + (replacement[i++] - '0');
                }
            } else if (braced) {
                while (i < replacement.size() && identifier(replacement[i])) ++i;
                slot = plan.number(replacement.substr(start, i - start));
            }
            if (braced && (i == replacement.size() || replacement[i++] != '}')) slot = no_index;
            break;
        }
        }
        if (slot >= match.slots.size()) { i = offset; dest += '$'; }
        else if (!match.slots[slot].empty()) append(dest, match.slots[slot].back().view(input));
    }
}

}  // namespace novaclr::vm::typed::regex_bcl

#endif
