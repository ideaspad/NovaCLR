#ifndef NOVACLR_VM_TYPED_REGEX_BIND_H
#define NOVACLR_VM_TYPED_REGEX_BIND_H

#include "vm/typed/regex_types.h"

namespace novaclr::vm::typed::regex_bcl {

// Signature strings are return type followed by arguments. B/I use distinct
// CLI tags. S/T distinguish a borrowed ReadOnlySpan<char> from a String.
inline bool signature_type(Shape& shape, char key, Type& type) {
    switch (key) {
    case 'E': {
        uint32_t token;
        if (!shape.take({18}) || !shape.type_ref(token) || !evaluator(shape.module(), token & 0xffffffu))
            return false;
        type = {Kind::Delegate, token};
        return true;
    }
    case 'J': type = {Kind::RangeValue}; return shape.take({17}) && shape.runtime("Range");
    case 'X': case 'Y': case 'Z': {
        uint32_t token;
        if (!shape.take({17}) || !shape.type_ref(token)) return false;
        type = value_type(shape.module(), token & 0xffffffu);
        return type.kind == (key == 'X' ? Kind::RegexMatchCursor :
                             key == 'Y' ? Kind::RegexSplitCursor : Kind::RegexValueMatch);
    }
    case 'V': type = {}; return shape.take({1});
    case 'B': type = {Kind::I32}; return shape.take({2});
    case 'I': type = {Kind::I32}; return shape.take({8});
    case 'T': type = {Kind::String}; return shape.take({14});
    case 'A': type = {Kind::StringArray}; return shape.take({0x1d, 14});
    case 'N': type = {Kind::Array}; return shape.take({0x1d, 8});
    case 'D': type = {Kind::TimeSpan}; return shape.take({0x11}) && shape.runtime("TimeSpan");
    case 'S':
        type = {Kind::ReadOnlyCharSpan};
        return shape.take({0x15, 0x11}) && shape.runtime("ReadOnlySpan`1") && shape.take({1, 3});
    }
    constexpr std::string_view classes = "RMGCLHFO";
    const auto index = classes.find(key);
    if (index == classes.npos) return false;
    const bool option = index == Options;
    type = option ? Type{Kind::I32} : Type{Kind::RegexReference, static_cast<uint32_t>(index)};
    uint32_t token;
    return shape.take({static_cast<uint8_t>(option ? 0x11 : 0x12)}) && shape.type_ref(token) &&
           assembly_type_ref(shape.module(), token & 0xffffffu, names[index], domain, identity);
}

inline bool bind(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity || (request.parent & 7u) != 1) return false;
    const auto cls = owner(request.module, request.parent >> 3);
    const auto value = value_type(request.module, request.parent >> 3);
    const auto name = request.name;
    if (evaluator(request.module, request.parent >> 3)) {
        const Type target{Kind::Delegate, 0x01000000u | (request.parent >> 3)};
        auto shape = request.shape;
        if (name == ".ctor" && shape.end({32, 2, 1, 28, 24})) {
            result = {{{}, {{Kind::Object}, {Kind::Function}}, true}, target, request.token,
                      Builtin::DelegateCtor};
            return true;
        }
        Type match;
        if (name == "Invoke" && shape.take({32, 1, 14}) && signature_type(shape, 'M', match) && shape.end()) {
            result = {{{Kind::String}, {match}, true}, target, request.token, Builtin::DelegateInvoke};
            return true;
        }
        if (name == "BeginInvoke" && shape.take({32, 3, 18}) && shape.runtime("IAsyncResult") &&
            signature_type(shape, 'M', match) && shape.take({18}) && shape.runtime("AsyncCallback") &&
            shape.end({28})) {
            result = {{{Kind::AsyncResult}, {match, {Kind::Null}, {Kind::Object}}, true}, target,
                      request.token, Builtin::DelegateAsync};
            return true;
        }
        if (name == "EndInvoke" && shape.take({32, 1, 14, 18}) &&
            shape.runtime("IAsyncResult") && shape.end()) {
            result = {{{Kind::String}, {{Kind::AsyncResult}}, true}, target, request.token, Builtin::DelegateAsync};
            return true;
        }
        return false;
    }
    if (cls == Options && value.kind == Kind::Void) return false;
    const auto accept = [&](Op op, bool instance, std::initializer_list<std::string_view> candidates) {
        for (const auto code : candidates) {
            auto shape = request.shape;
            Signature sig{{}, {}, instance};
            if (!shape.take({static_cast<uint8_t>(instance ? 0x20 : 0), static_cast<uint8_t>(code.size() - 1)}) ||
                !signature_type(shape, code.front(), sig.result)) continue;
            for (char key : code.substr(1)) {
                Type type;
                if (!signature_type(shape, key, type)) break;
                sig.parameters.push_back(type);
            }
            if (sig.parameters.size() + 1 != code.size() || !shape.end()) continue;
            const auto target = value.kind != Kind::Void ? value :
                instance ? Type{Kind::RegexReference, cls} : Type{};
            result = {std::move(sig), target, request.token, Builtin::RegexMember, static_cast<uint32_t>(op)};
            return true;
        }
        return false;
    };
    if (value.kind == Kind::RegexValueMatch) {
        if (name == "get_Index") return accept(Op::ValueIndex, true, {"I"});
        if (name == "get_Length") return accept(Op::ValueLength, true, {"I"});
        return false;
    }
    if (value.kind != Kind::Void) {
        const bool match = value.kind == Kind::RegexMatchCursor;
        if (name == "GetEnumerator") return accept(Op::CopyCursor, true, {match ? "X" : "Y"});
        if (name == "MoveNext") return accept(Op::Advance, true, {"B"});
        if (name == "get_Current") return accept(Op::Current, true, {match ? "Z" : "J"});
        return false;
    }
    if (cls == Regex) {
        if (name == ".ctor") return accept(Op::Construct, true, {"VT", "VTO", "VTOD"});
        if (name == "get_CacheSize") return accept(Op::CacheSize, false, {"I"});
        if (name == "set_CacheSize") return accept(Op::SetCacheSize, false, {"VI"});
        if (name == "get_Options") return accept(Op::Options, true, {"O"});
        if (name == "get_MatchTimeout") return accept(Op::Timeout, true, {"D"});
        if (name == "get_RightToLeft") return accept(Op::RightToLeft, true, {"B"});
        if (name == "Escape") return accept(Op::Escape, false, {"TT"});
        if (name == "Unescape") return accept(Op::Unescape, false, {"TT"});
        if (name == "GetGroupNames") return accept(Op::Names, true, {"A"});
        if (name == "GetGroupNumbers") return accept(Op::Numbers, true, {"N"});
        if (name == "GroupNameFromNumber") return accept(Op::NameOf, true, {"TI"});
        if (name == "GroupNumberFromName") return accept(Op::NumberOf, true, {"IT"});
        if (name == "EnumerateMatches")
            return accept(Op::EnumerateMatches, true, {"XS", "XSI"}) ||
                   accept(Op::EnumerateMatches, false, {"XST", "XSTO", "XSTOD"});
        if (name == "EnumerateSplits")
            return accept(Op::EnumerateSplits, true, {"YS", "YSI", "YSII"}) ||
                   accept(Op::EnumerateSplits, false, {"YST", "YSTO", "YSTOD"});
        if (name == "IsMatch") return accept(Op::IsMatch, true, {"BT", "BTI", "BS", "BSI"}) ||
            accept(Op::IsMatch, false, {"BTT", "BTTO", "BTTOD", "BST", "BSTO", "BSTOD"});
        if (name == "Count") return accept(Op::Count, true, {"IT", "IS", "ISI"}) ||
            accept(Op::Count, false, {"ITT", "ITTO", "ITTOD", "IST", "ISTO", "ISTOD"});
        if (name == "Match") return accept(Op::Match, true, {"MT", "MTI", "MTII"}) ||
            accept(Op::Match, false, {"MTT", "MTTO", "MTTOD"});
        if (name == "Matches") return accept(Op::Matches, true, {"LT", "LTI"}) ||
            accept(Op::Matches, false, {"LTT", "LTTO", "LTTOD"});
        if (name == "Replace") return accept(Op::Replace, true, {"TTT", "TTTI", "TTTII", "TTE", "TTEI", "TTEII"}) ||
            accept(Op::Replace, false, {"TTTT", "TTTTO", "TTTTOD", "TTTE", "TTTEO", "TTTEOD"});
        if (name == "Split") return accept(Op::Split, true, {"AT", "ATI", "ATII"}) ||
            accept(Op::Split, false, {"ATT", "ATTO", "ATTOD"});
    } else if (cls == Capture) {
        if (name == "get_Index") return accept(Op::Index, true, {"I"});
        if (name == "get_Length") return accept(Op::Length, true, {"I"});
        if (name == "get_Value") return accept(Op::Value, true, {"T"});
        if (name == "get_ValueSpan") return accept(Op::ValueSpan, true, {"S"});
    } else if (cls == Group) {
        if (name == "get_Success") return accept(Op::Success, true, {"B"});
        if (name == "get_Name") return accept(Op::Name, true, {"T"});
        if (name == "get_Captures") return accept(Op::Captures, true, {"F"});
        if (name == "Synchronized") return accept(Op::Synchronized, false, {"GG"});
    } else if (cls == Match) {
        if (name == "get_Groups") return accept(Op::Groups, true, {"H"});
        if (name == "NextMatch") return accept(Op::Next, true, {"M"});
        if (name == "get_Empty") return accept(Op::Empty, false, {"M"});
        if (name == "Result") return accept(Op::Result, true, {"TT"});
        if (name == "Synchronized") return accept(Op::Synchronized, false, {"MM"});
    } else {
        if (name == "get_Count") return accept(Op::ListCount, true, {"I"});
        if (name == "get_IsReadOnly") return accept(Op::ReadOnly, true, {"B"});
        if (name == "get_IsSynchronized") return accept(Op::IsSynchronized, true, {"B"});
        if (cls == GroupList && name == "TryGetValue") {
            auto shape = request.shape;
            Type group;
            if (!shape.take({32, 2, 2, 14, 16}) || !signature_type(shape, 'G', group) || !shape.end())
                return false;
            const Type output{Kind::ReferenceAddress, static_cast<uint32_t>(Kind::RegexReference)};
            result = {{{Kind::I32}, {{Kind::String}, output}, true}, {Kind::RegexReference, GroupList},
                      request.token, Builtin::RegexMember, static_cast<uint32_t>(Op::TryGroup)};
            return true;
        }
        if (cls == GroupList && name == "ContainsKey") return accept(Op::Contains, true, {"BT"});
        if (name == "get_Item") {
            if (cls == GroupList) return accept(Op::Item, true, {"GI", "GT"});
            return accept(Op::Item, true, {cls == MatchList ? "MI" : "CI"});
        }
    }
    return false;
}

}  // namespace novaclr::vm::typed::regex_bcl

#endif
