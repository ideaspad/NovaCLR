#ifndef NOVACLR_VM_TYPED_REGEX_TYPES_H
#define NOVACLR_VM_TYPED_REGEX_TYPES_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed::regex_bcl {

constexpr std::string_view identity =
    "System.Text.RegularExpressions, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
constexpr std::string_view domain = "System.Text.RegularExpressions";
enum Class : uint32_t { Regex, Match, Group, Capture, MatchList, GroupList, CaptureList, Options };
constexpr std::string_view names[] = {
    "Regex", "Match", "Group", "Capture", "MatchCollection", "GroupCollection", "CaptureCollection", "RegexOptions"
};

inline Class owner(const Module& module, uint32_t row) {
    for (uint32_t i = 0; i < Options; ++i) {
        if (assembly_type_ref(module, row, names[i], domain, identity)) return static_cast<Class>(i);
    }
    return Options;
}

inline bool cursor(Kind kind) {
    return kind == Kind::RegexMatchCursor || kind == Kind::RegexSplitCursor || kind == Kind::RegexValueMatch;
}

inline Type value_type(const Module& module, uint32_t row) {
    if (!row || row > module.tables.count(1)) return {};
    if (assembly_type_ref(module, row, "ValueMatch", domain, identity)) return {Kind::RegexValueMatch};
    const auto scope = module.tables.get(1, row, 0);
    if ((scope & 3u) != 3 || !module.tables.string(module.tables.get(1, row, 2)).empty() ||
        !assembly_type_ref(module, scope >> 2, "Regex", domain, identity)) return {};
    const auto name = module.tables.string(module.tables.get(1, row, 1));
    if (name == "ValueMatchEnumerator") return {Kind::RegexMatchCursor};
    if (name == "ValueSplitEnumerator") return {Kind::RegexSplitCursor};
    return {};
}

enum class Op : uint32_t {
    Construct, Options, Timeout, RightToLeft, Escape, Unescape, Names, Numbers, NameOf, NumberOf,
    IsMatch, Count, Match, Matches, Replace, Split, EnumerateMatches, EnumerateSplits,
    Index, Length, Value, ValueSpan,
    CacheSize, SetCacheSize,
    Success, Name, Captures, Groups, Next, Empty, Result, Synchronized, Item, Contains,
    ListCount, ReadOnly, IsSynchronized,
    CopyCursor, Advance, Current, ValueIndex, ValueLength, Dispose, TryGroup
};

inline bool evaluator(const Module& module, uint32_t row) {
    return assembly_type_ref(module, row, "MatchEvaluator", domain, identity);
}

// foreach emits constrained. IDisposable.Dispose for the two ref-struct
// enumerators. Validate both the nested type and interface member tokens.
inline bool dispose(const Module& module, uint32_t method, uint32_t constraint, Call& result) {
    const auto rid = method & 0xffffffu;
    if ((constraint >> 24) != 1 || (method >> 24) != 10 || !rid || rid > module.tables.count(10))
        return false;
    const auto type = value_type(module, constraint & 0xffffffu);
    if (type.kind != Kind::RegexMatchCursor && type.kind != Kind::RegexSplitCursor) return false;
    const auto parent = module.tables.get(10, rid, 0);
    if ((parent & 7u) != 1 || !runtime_type(module, parent >> 3, "IDisposable") ||
        module.tables.string(module.tables.get(10, rid, 1)) != "Dispose" ||
        !Shape(module, module.tables.blob(module.tables.get(10, rid, 2))).end({32, 0, 1})) return false;
    result = {{{}, {}, true}, type, method, Builtin::RegexMember, static_cast<uint32_t>(Op::Dispose)};
    return true;
}

}  // namespace novaclr::vm::typed::regex_bcl

#endif
