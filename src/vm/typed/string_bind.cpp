#include "vm/typed/string_bind.h"
#include "vm/typed/invariant_property.h"
#include "vm/typed/strings.h"

#include <cstdint>
#include <utility>
#include <vector>

namespace novaclr::vm::typed {
namespace {

constexpr Type i32{Kind::I32};
constexpr Type string_type{Kind::String};
constexpr Type null_type{Kind::Null};
constexpr Type culture = runtime_culture_provider;

bool comparison_type(Shape shape) {
    return shape.take({0x11}) && shape.runtime("StringComparison") && shape.end();
}

bool span_of_char(Shape& shape, bool writable) {
    return shape.take({0x15, 0x11}) && shape.runtime(writable ? "Span`1" : "ReadOnlySpan`1") &&
           shape.take({1, 3});
}

bool bind_comparer(const BindingRequest& request, Call& result) {
    if (request.instantiated) return false;
    constexpr Type comparer{Kind::StringComparer};
    const auto bind = [&](ComparerOp op, Type type, std::vector<Type> args, bool instance) {
        result = {{type, std::move(args), instance}, comparer, request.token, Builtin::StringComparer,
                  static_cast<uint32_t>(op)};
        return true;
    };
    auto shape = request.shape;
    const auto name = request.name;
    if (name == "Create") {
        if (!shape.take({0, 2, 0x12}) || !shape.runtime("StringComparer") ||
            !shape.take({0x12}) || !shape.runtime("CultureInfo", "System.Globalization")) return false;
        if (shape.end({2})) return bind(ComparerOp::Create, comparer, {culture, i32}, false);
        if (shape.take({0x11}) && shape.runtime("CompareOptions", "System.Globalization") && shape.end()) {
            return bind(ComparerOp::CreateOptions, comparer, {culture, i32}, false);
        }
        return false;
    }
    if (name == "IsWellKnownCultureAwareComparer") {
        if (!shape.take({0, 3, 2, 0x15, 0x12}) ||
            !shape.runtime("IEqualityComparer`1", "System.Collections.Generic") ||
            !shape.take({1, 0x0e, 0x10, 0x12}) || !shape.runtime("CompareInfo", "System.Globalization") ||
            !shape.take({0x10, 0x11}) || !shape.runtime("CompareOptions", "System.Globalization") ||
            !shape.end()) return false;
        return bind(ComparerOp::IsCulture, i32, {comparer, {Kind::CompareInfoAddress}, {Kind::ByRef}}, false);
    }
    if (name == "FromComparison") {
        if (!shape.take({0, 1, 0x12}) || !shape.runtime("StringComparer") || !comparison_type(shape)) return false;
        return bind(ComparerOp::FromComparison, comparer, {i32}, false);
    }
    if (name == "IsWellKnownOrdinalComparer") {
        if (!shape.take({0, 2, 2, 0x15, 0x12}) ||
            !shape.runtime("IEqualityComparer`1", "System.Collections.Generic") ||
            !shape.end({1, 0x0e, 0x10, 2})) return false;
        return bind(ComparerOp::IsOrdinal, i32, {comparer, {Kind::ByRef, 2}}, false);
    }
    if (name == "Compare" || name == "Equals" || name == "GetHashCode") {
        const auto op = name == "Compare" ? ComparerOp::Compare :
            name == "Equals" ? ComparerOp::Equals : ComparerOp::Hash;
        const bool hash = op == ComparerOp::Hash;
        if (!shape.take({0x20, static_cast<uint8_t>(hash ? 1 : 2),
                         static_cast<uint8_t>(op == ComparerOp::Equals ? 2 : 8)})) return false;
        const bool strings = hash ? shape.end({0x0e}) : shape.end({0x0e, 0x0e});
        if (!strings && !(hash ? shape.end({0x1c}) : shape.end({0x1c, 0x1c}))) return false;
        const Type arg = strings ? string_type : Type{Kind::Object};
        return bind(op, i32, std::vector<Type>(hash ? 1 : 2, arg), true);
    }
    if (!shape.take({0, 0, 0x12}) || !shape.runtime("StringComparer") || !shape.end()) return false;
    static constexpr std::pair<std::string_view, ComparerOp> getters[] = {
        {"get_CurrentCulture", ComparerOp::Current}, {"get_CurrentCultureIgnoreCase", ComparerOp::CurrentIgnoreCase},
        {"get_InvariantCulture", ComparerOp::Invariant},
        {"get_InvariantCultureIgnoreCase", ComparerOp::InvariantIgnoreCase},
        {"get_Ordinal", ComparerOp::Ordinal}, {"get_OrdinalIgnoreCase", ComparerOp::OrdinalIgnoreCase}
    };
    for (const auto& getter : getters) {
        if (getter.first == name) return bind(getter.second, comparer, {}, false);
    }
    return false;
}

bool bind_invariant_info(const BindingRequest& request, Call& result, bool number) {
    if (request.instantiated || request.forwarding_exception || request.int_comparer) return false;
    using Op = StringOp;
    const auto owner = number ? invariant_number_info : invariant_text_info;
    const auto type_name = number ? "NumberFormatInfo" : "TextInfo";
    const auto bind = [&](Op op, Type type, std::vector<Type> args = {}, bool instance = true) {
        result = {{type, std::move(args), instance}, owner, request.token,
                  Builtin::StringExtra, static_cast<uint32_t>(op)};
        return true;
    };
    const auto name = request.name;
    auto shape = request.shape;
    if (name == "ReadOnly") {
        return shape.take({0, 1, 0x12}) && shape.runtime(type_name, "System.Globalization") &&
               shape.take({0x12}) && shape.runtime(type_name, "System.Globalization") && shape.end() &&
               bind(Op::CultureReadOnly, owner, {owner}, false);
    }
    if (name == "get_IsReadOnly" && shape.end({0x20, 0, 2})) return bind(Op::ProviderReadOnly, i32);
    if (number && name == ".ctor" && shape.end({0x20, 0, 1})) {
        result = {{{}, {}, true}, owner, request.token, Builtin::StringExtraCtor, static_cast<uint32_t>(Op::NewNumberInfo)};
        return true;
    }
    if (!number) {
        if (name == "get_CultureName" && shape.end({0x20, 0, 14})) return bind(Op::CultureName, string_type);
        if (name == "get_ListSeparator" && shape.end({0x20, 0, 14})) return bind(Op::ListSeparator, string_type);
        if (name == "set_ListSeparator" && shape.end({0x20, 1, 1, 14})) return bind(Op::ListSeparator, {}, {string_type});
        if (name == "ToTitleCase" && shape.end({0x20, 1, 14, 14})) return bind(Op::TextTitle, string_type, {string_type});
        if (name == "get_IsRightToLeft" && shape.end({0x20, 0, 2})) return bind(Op::CultureFalse, i32);
        if (name == "ToUpper" || name == "ToLower") {
            const bool upper = name == "ToUpper";
            if (shape.end({0x20, 1, 3, 3})) return bind(upper ? Op::TextUpperUnit : Op::TextLowerUnit, i32, {i32});
            if (shape.end({0x20, 1, 14, 14})) return bind(upper ? Op::TextUpper : Op::TextLower, string_type, {string_type});
        }
        if (!shape.end({0x20, 0, 8})) return false;
        if (name == "get_LCID") return bind(Op::CultureId, i32);
        if (name == "get_ANSICodePage") return bind(Op::AnsiPage, i32);
        if (name == "get_OEMCodePage") return bind(Op::OemPage, i32);
        if (name == "get_MacCodePage") return bind(Op::MacPage, i32);
        if (name == "get_EBCDICCodePage") return bind(Op::EbcdicPage, i32);
        return false;
    }
    if (name == "get_CurrentInfo" || name == "get_InvariantInfo") {
        return shape.take({0, 0, 0x12}) && shape.runtime(type_name, "System.Globalization") &&
               shape.end() && bind(Op::NumberInfo, owner, {}, false);
    }
    if (name == "GetInstance") {
        return shape.take({0, 1, 0x12}) && shape.runtime(type_name, "System.Globalization") &&
               shape.take({0x12}) && shape.runtime("IFormatProvider") && shape.end() &&
               bind(Op::NumberProvider, owner, {number_provider}, false);
    }
    if (name == "get_NativeDigits" && shape.end({0x20, 0, 0x1d, 14})) {
        return bind(Op::NativeDigits, {Kind::StringArray});
    }
    if (name == "set_NativeDigits" && shape.end({0x20, 1, 1, 0x1d, 14})) {
        return bind(Op::NativeDigits, {}, {{Kind::StringArray}});
    }
    const bool setter = name.substr(0, 4) == "set_";
    if (!setter && name.substr(0, 4) != "get_") return false;
    const auto property = name.substr(4);
    if (property == "NumberGroupSizes" || property == "CurrencyGroupSizes" || property == "PercentGroupSizes") {
        const auto op = property == "NumberGroupSizes" ? Op::GroupSizes :
                        property == "CurrencyGroupSizes" ? Op::CurrencyGroups : Op::PercentGroups;
        return setter ? shape.end({0x20, 1, 1, 0x1d, 8}) && bind(op, {}, {{Kind::Array}}) :
                        shape.end({0x20, 0, 0x1d, 8}) && bind(op, {Kind::Array});
    }
    for (const auto& item : number_properties) {
        if (item.name != name.substr(4)) continue;
        if (!(setter ? shape.take({0x20, 1, 1}) : shape.take({0x20, 0}))) return false;
        if (item.op == Op::DigitShape) {
            if (!shape.take({0x11}) || !shape.runtime("DigitShapes", "System.Globalization") || !shape.end()) return false;
        } else if (!shape.end({static_cast<uint8_t>(item.text ? 14 : 8)})) return false;
        const auto type = item.text ? string_type : i32;
        return setter ? bind(item.op, {}, {type}) : bind(item.op, type);
    }
    return false;
}

bool bind_globalization(const BindingRequest& request, Call& result, bool provider) {
    if (request.instantiated || request.forwarding_exception || request.int_comparer) return false;
    constexpr Type info{Kind::CompareInfo};
    using Op = StringOp;
    const auto bind = [&](Op op, Type type, std::vector<Type> args, bool instance = true) {
        result = {{type, std::move(args), instance}, provider ? culture : info, request.token,
                  Builtin::StringExtra, static_cast<uint32_t>(op)};
        return true;
    };
    const auto name = request.name;
    auto shape = request.shape;
    if (name == "get_Name" && shape.end({0x20, 0, 14})) return bind(Op::CultureName, string_type, {});
    if (name == "get_LCID" && shape.end({0x20, 0, 8})) return bind(Op::CultureId, i32, {});
    if (provider) {
        if (name == ".ctor") {
            for (const auto tag : {uint8_t{14}, uint8_t{8}}) {
                for (const auto count : {uint8_t{1}, uint8_t{2}}) {
                    auto cursor = request.shape;
                    if (!cursor.take({0x20, count, 1, tag}) || (count == 2 && !cursor.take({2})) || !cursor.end()) continue;
                    const auto op = tag == 14 ? Op::NewCultureName : Op::NewCultureId;
                    result = {{{}, {tag == 14 ? string_type : i32}, true}, culture, request.token,
                              Builtin::StringExtraCtor, static_cast<uint32_t>(op)};
                    if (count == 2) result.signature.parameters.push_back(i32);
                    return true;
                }
            }
            return false;
        }
        if (name == "CreateSpecificCulture") {
            return shape.take({0, 1, 0x12}) && shape.runtime("CultureInfo", "System.Globalization") &&
                   shape.end({14}) && bind(Op::SpecificCulture, culture, {string_type}, false);
        }
        if (name == "GetConsoleFallbackUICulture") {
            return shape.take({0x20, 0, 0x12}) && shape.runtime("CultureInfo", "System.Globalization") &&
                   shape.end() && bind(Op::ConsoleCulture, culture, {});
        }
        if (name == "get_DefaultThreadCurrentCulture" || name == "get_DefaultThreadCurrentUICulture") {
            const auto op = name == "get_DefaultThreadCurrentCulture" ? Op::DefaultCulture : Op::DefaultUICulture;
            return shape.take({0, 0, 0x12}) && shape.runtime("CultureInfo", "System.Globalization") &&
                   shape.end() && bind(op, culture, {}, false);
        }
        if (name == "set_DefaultThreadCurrentCulture" || name == "set_DefaultThreadCurrentUICulture") {
            const auto op = name == "set_DefaultThreadCurrentCulture" ? Op::DefaultCulture : Op::DefaultUICulture;
            return shape.take({0, 1, 1, 0x12}) && shape.runtime("CultureInfo", "System.Globalization") &&
                   shape.end() && bind(op, {}, {culture}, false);
        }
        if (name == "GetCultureInfo" || name == "GetCultureInfoByIetfLanguageTag" || name == "ReadOnly") {
            const bool single = shape.take({0, 1, 0x12});
            if (!single && (name != "GetCultureInfo" || !shape.take({0, 2, 0x12}))) return false;
            if (!shape.runtime("CultureInfo", "System.Globalization")) return false;
            if (name == "ReadOnly") {
                return shape.take({0x12}) && shape.runtime("CultureInfo", "System.Globalization") &&
                       shape.end() && bind(Op::CultureReadOnly, culture, {culture}, false);
            }
            if (single && shape.end({14})) return bind(Op::CultureByName, culture, {string_type}, false);
            if (single && name == "GetCultureInfo" && shape.end({8})) return bind(Op::CultureById, culture, {i32}, false);
            if (!single && shape.end({14, 2})) return bind(Op::CultureByName, culture, {string_type, i32}, false);
            if (!single && shape.end({14, 14})) return bind(Op::CultureByPair, culture, {string_type, string_type}, false);
            return false;
        }
        if (shape.end({0x20, 0, 14})) {
            if (name == "get_IetfLanguageTag") return bind(Op::CultureName, string_type, {});
            if (name == "get_DisplayName" || name == "get_EnglishName" || name == "get_NativeName") {
                return bind(Op::CultureDisplay, string_type, {});
            }
            if (name == "get_ThreeLetterISOLanguageName") return bind(Op::CultureIso3, string_type, {});
            if (name == "get_ThreeLetterWindowsLanguageName") return bind(Op::CultureWindows3, string_type, {});
            if (name == "get_TwoLetterISOLanguageName") return bind(Op::CultureIso, string_type, {});
        }
        if (shape.end({0x20, 0, 2})) {
            if (name == "get_IsReadOnly") return bind(Op::ProviderReadOnly, i32, {});
            if (name == "get_IsNeutralCulture" || name == "get_UseUserOverride") return bind(Op::CultureFalse, i32, {});
        }
        if (name == "get_KeyboardLayoutId" && shape.end({0x20, 0, 8})) return bind(Op::CultureId, i32, {});
        if (name == "get_CultureTypes" && shape.take({0x20, 0, 0x11}) &&
            shape.runtime("CultureTypes", "System.Globalization") && shape.end()) {
            return bind(Op::CultureTypes, i32, {});
        }
        if (!shape.take({0x20, 0, 0x12})) return false;
        if (name == "get_NumberFormat" && shape.runtime("NumberFormatInfo", "System.Globalization") && shape.end()) {
            return bind(Op::NumberInfo, invariant_number_info, {});
        }
        if (name == "get_TextInfo" && shape.runtime("TextInfo", "System.Globalization") && shape.end()) {
            return bind(Op::TextInfo, invariant_text_info, {});
        }
        if (name == "get_Parent" && shape.runtime("CultureInfo", "System.Globalization") && shape.end()) {
            return bind(Op::CultureParent, culture, {});
        }
        if (name == "get_CompareInfo" && shape.runtime("CompareInfo", "System.Globalization") && shape.end()) {
            return bind(Op::CultureCompare, info, {});
        }
        return false;
    }
    if (name == "IsSortable" && shape.take({0, 1, 2})) {
        auto cursor = shape;
        if (span_of_char(cursor, false) && cursor.end())
            return bind(Op::SortableText, i32, {{Kind::ReadOnlyCharSpan}}, false);
        auto rune = shape;
        if (rune.take({0x11}) && rune.runtime("Rune", "System.Text") && rune.end())
            return bind(Op::SortableText, i32, {{Kind::Rune}}, false);
        if (shape.end({3})) return bind(Op::SortableChar, i32, {i32}, false);
        if (shape.end({14})) return bind(Op::SortableText, i32, {string_type}, false);
        return false;
    }
    if (name == "GetCompareInfo" && shape.take({0, 1, 0x12}) && shape.runtime("CompareInfo", "System.Globalization")) {
        if (shape.end({14})) return bind(Op::LookupName, info, {string_type}, false);
        if (shape.end({8})) return bind(Op::LookupId, info, {i32}, false);
        return false;
    }
    // Keep char, Int32 and CompareOptions distinct even though all use an I4 stack slot.
    const auto options = [](Shape& cursor) {
        return cursor.take({0x11}) && cursor.runtime("CompareOptions", "System.Globalization");
    };
    const bool edge_test = name == "IsPrefix" || name == "IsSuffix";
    const bool search = name == "IndexOf" || name == "LastIndexOf";
    if (edge_test || search || name == "Compare" || name == "GetHashCode") {
        auto cursor = shape;
        const auto count = static_cast<uint8_t>(name == "GetHashCode" ? 2 : 3);
        const auto tag = static_cast<uint8_t>(edge_test ? 2 : 8);
        const bool output = (edge_test || search) && cursor.take({0x20, 4, tag});
        if ((output || cursor.take({0x20, count, tag})) && span_of_char(cursor, false)) {
            constexpr Type span{Kind::ReadOnlyCharSpan};
            std::vector<Type> args{span};
            if (count == 3) {
                if (span_of_char(cursor, false)) args.push_back(span);
                else if (search && !output && cursor.take({0x11}) && cursor.runtime("Rune", "System.Text")) {
                    args.push_back({Kind::Rune});
                } else return false;
            }
            if (!options(cursor)) return false;
            args.push_back(i32);
            if (output) {
                if (!cursor.take({0x10, 8})) return false;
                args.push_back({Kind::ByRef});
            }
            if (!cursor.end()) return false;
            const auto op = name == "Compare" ? Op::InfoCompare : name == "GetHashCode" ? Op::InfoHash :
                name == "IsPrefix" ? Op::InfoPrefix : name == "IsSuffix" ? Op::InfoSuffix :
                name == "IndexOf" ? Op::InfoIndexOptions : Op::InfoLastOptions;
            return bind(op, i32, std::move(args));
        }
    }
    for (uint8_t count = 2; count <= 7; ++count) {
        const bool edge = name == "IsPrefix" || name == "IsSuffix";
        if (!shape.take({0x20, count, static_cast<uint8_t>(edge ? 2 : 8), 14})) continue;
        if (name == "GetHashCode" && count == 2 && options(shape) && shape.end()) {
            return bind(Op::InfoHash, i32, {string_type, i32});
        }
        if (edge && shape.take({14})) {
            std::vector<Type> parameters{string_type, string_type};
            if (count == 3 && options(shape)) parameters.push_back(i32);
            return parameters.size() == count && shape.end() &&
                   bind(name == "IsPrefix" ? Op::InfoPrefix : Op::InfoSuffix, i32, std::move(parameters));
        }
        if (name == "Compare") {
            std::vector<Type> parameters{string_type};
            for (int side = 0; side != 2; ++side) {
                if (side) {
                    if (!shape.take({14})) return false;
                    parameters.push_back(string_type);
                }
                for (int j = 1; j < count / 2; ++j) {
                    if (!shape.take({8})) return false;
                    parameters.push_back(i32);
                }
            }
            if (count % 2 && options(shape)) parameters.push_back(i32);
            return parameters.size() == count && shape.end() && bind(Op::InfoCompare, i32, std::move(parameters));
        }
        if (count > 5 || (name != "IndexOf" && name != "LastIndexOf")) return false;
        const bool unit = shape.take({3});
        if (!unit && !shape.take({14})) return false;
        std::vector<Type> parameters{string_type, unit ? i32 : string_type};
        while (parameters.size() < 4 && shape.take({8})) parameters.push_back(i32);
        const bool explicit_options = options(shape);
        if (explicit_options) parameters.push_back(i32);
        if (parameters.size() != count || !shape.end()) return false;
        if (name == "LastIndexOf") {
            const auto op = unit ? (explicit_options ? Op::InfoLastUnitOptions : Op::InfoLastUnit)
                                 : (explicit_options ? Op::InfoLastOptions : Op::InfoLast);
            return bind(op, i32, std::move(parameters));
        }
        const auto op = unit ? (explicit_options ? Op::InfoUnitOptions : Op::InfoUnit)
                             : (explicit_options ? Op::InfoIndexOptions : Op::InfoIndex);
        return bind(op, i32, std::move(parameters));
    }
    return false;
}

bool bind_culture(const BindingRequest& request, Call& result) {
    const auto name = request.name;
    auto shape = request.shape;
    const auto bind = [&](StringOp op, Type type, std::vector<Type> parameters, bool instance = true) {
        result = {{type, std::move(parameters), instance}, string_type, request.token,
                  Builtin::StringExtra, static_cast<uint32_t>(op)};
        return true;
    };
    const auto trailing_culture = [](Shape cursor) {
        return cursor.take({0x12}) && cursor.runtime("CultureInfo", "System.Globalization") && cursor.end();
    };
    if (name == "ToLower" || name == "ToUpper") {
        const auto op = name == "ToUpper" ? StringOp::Upper : StringOp::Lower;
        if (shape.end({0x20, 0, 0x0e})) return bind(op, string_type, {});
        if (shape.take({0x20, 1, 0x0e}) && trailing_culture(shape)) return bind(op, string_type, {culture});
    } else if (name == "Normalize" || name == "IsNormalized") {
        const bool test = name == "IsNormalized";
        const auto type = test ? i32 : string_type;
        const auto tag = static_cast<uint8_t>(test ? 2 : 0x0e);
        const auto op = test ? StringOp::IsNormalized : StringOp::Normalize;
        if (shape.end({0x20, 0, tag})) return bind(op, type, {});
        if (shape.take({0x20, 1, tag, 0x11}) && shape.runtime("NormalizationForm", "System.Text") &&
            shape.end()) return bind(op, type, {i32});
    } else if (name == "StartsWith" || name == "EndsWith") {
        const auto op = name == "StartsWith" ? StringOp::Prefix : StringOp::Suffix;
        if (shape.end({0x20, 1, 2, 0x0e})) return bind(op, i32, {string_type});
        if (shape.take({0x20, 3, 2, 0x0e, 2}) && trailing_culture(shape)) {
            return bind(op, i32, {string_type, i32, culture});
        }
    } else if (name == "Replace") {
        if (shape.take({0x20, 4, 0x0e, 0x0e, 0x0e, 2}) && trailing_culture(shape)) {
            return bind(StringOp::CultureReplace, string_type, {string_type, string_type, i32, culture});
        }
    } else if (name == "IndexOf" || name == "LastIndexOf") {
        const auto op = name == "IndexOf" ? StringOp::Find : StringOp::FindLast;
        if (shape.end({0x20, 1, 8, 0x0e})) return bind(op, i32, {string_type});
        if (shape.end({0x20, 2, 8, 0x0e, 8})) return bind(op, i32, {string_type, i32});
        if (shape.end({0x20, 3, 8, 0x0e, 8, 8})) return bind(op, i32, {string_type, i32, i32});
    } else if (name == "CompareTo") {
        if (shape.end({0x20, 1, 8, 0x0e})) return bind(StringOp::CompareTo, i32, {string_type});
        if (shape.end({0x20, 1, 8, 0x1c})) return bind(StringOp::CompareTo, i32, {{Kind::Object}});
    } else if (name == "Compare") {
        for (uint8_t count = 2; count <= 7; ++count) {
            auto cursor = request.shape;
            const bool range = count >= 5;
            if (!cursor.take({0, count, 8}) ||
                !(range ? cursor.take({0x0e, 8, 0x0e, 8, 8}) : cursor.take({0x0e, 0x0e}))) continue;
            std::vector<Type> parameters = range ? std::vector<Type>{string_type, i32, string_type, i32, i32}
                                                 : std::vector<Type>{string_type, string_type};
            if (parameters.size() < count) {
                if (!cursor.take({2})) continue;
                parameters.push_back(i32);
            }
            if (parameters.size() < count) {
                if (!trailing_culture(cursor)) continue;
                parameters.push_back(culture);
            } else if (!cursor.end()) continue;
            return bind(range ? StringOp::CompareRange : StringOp::Compare, i32, std::move(parameters), false);
        }
    }
    return false;
}

bool bind_more(const BindingRequest& request, Call& result) {
    constexpr Type chars{Kind::CharArray}, strings{Kind::StringArray}, objects{Kind::ObjectArray};
    constexpr Type span{Kind::CharSpan}, read_span{Kind::ReadOnlyCharSpan};
    const auto name = request.name;
    const auto bind = [&](StringOp op, Type type, std::vector<Type> args, bool instance = true) {
        const auto builtin = name == ".ctor" ? Builtin::StringExtraCtor : Builtin::StringExtra;
        result = {{type, std::move(args), instance}, string_type, request.token, builtin,
                  static_cast<uint32_t>(op)};
        return true;
    };
    auto shape = request.shape;
    if (name == "GetPinnableReference") {
        if (!shape.take({0x20, 0, 0x1f}) || !shape.runtime("InAttribute", "System.Runtime.InteropServices") ||
            !shape.end({0x10, 3})) return false;
        return bind(StringOp::Pin, {Kind::CharAddress}, {});
    }
    if (name == "GetHashCode") {
        if (shape.end({0x20, 0, 8})) return bind(StringOp::HashText, i32, {});
        if (shape.take({0x20, 1, 8}) && comparison_type(shape)) return bind(StringOp::HashText, i32, {i32});
        for (uint8_t n = 1; n <= 2; ++n) {
            auto cursor = request.shape;
            if (!cursor.take({0, n, 8}) || !span_of_char(cursor, false)) continue;
            if (n == 1 && cursor.end()) return bind(StringOp::HashSpan, i32, {read_span}, false);
            if (n == 2 && comparison_type(cursor)) return bind(StringOp::HashSpan, i32, {read_span, i32}, false);
        }
        return false;
    }
    if (name == ".ctor") {
        constexpr Type pointer{Kind::StackPtr};
        if (shape.end({0x20, 1, 1, 0x0f, 3})) return bind(StringOp::WidePtr, {}, {pointer});
        if (shape.end({0x20, 1, 1, 0x0f, 4})) return bind(StringOp::NarrowPtr, {}, {pointer});
        if (shape.end({0x20, 3, 1, 0x0f, 3, 8, 8})) return bind(StringOp::WidePtr, {}, {pointer, i32, i32});
        if (shape.end({0x20, 3, 1, 0x0f, 4, 8, 8})) return bind(StringOp::NarrowPtr, {}, {pointer, i32, i32});
        auto encoded = shape;
        if (encoded.take({0x20, 4, 1, 0x0f, 4, 8, 8, 0x12}) &&
            encoded.runtime("Encoding", "System.Text") && encoded.end()) {
            return bind(StringOp::NarrowPtr, {}, {pointer, i32, i32, null_type});
        }
        if (shape.end({0x20, 1, 1, 0x1d, 3})) return bind(StringOp::ArrayCtor, {}, {chars});
        if (shape.end({0x20, 3, 1, 0x1d, 3, 8, 8})) return bind(StringOp::ArrayCtor, {}, {chars, i32, i32});
        if (shape.take({0x20, 1, 1}) && span_of_char(shape, false) && shape.end()) {
            return bind(StringOp::SpanCtor, {}, {read_span});
        }
    } else if (name == "ToCharArray") {
        if (shape.end({0x20, 0, 0x1d, 3})) return bind(StringOp::ToArray, chars, {});
        if (shape.end({0x20, 2, 0x1d, 3, 8, 8})) return bind(StringOp::ToArray, chars, {i32, i32});
    } else if (name == "CopyTo" || name == "TryCopyTo") {
        const bool attempt = name == "TryCopyTo";
        if (!attempt && shape.end({0x20, 4, 1, 8, 0x1d, 3, 8, 8})) {
            return bind(StringOp::CopyArray, {}, {i32, chars, i32, i32});
        }
        if (shape.take({0x20, 1, static_cast<uint8_t>(attempt ? 2 : 1)}) && span_of_char(shape, true) && shape.end()) {
            return bind(attempt ? StringOp::TryCopy : StringOp::CopySpan, attempt ? i32 : Type{}, {span});
        }
    } else if (name == "IndexOfAny" || name == "LastIndexOfAny") {
        const auto op = name == "IndexOfAny" ? StringOp::IndexAny : StringOp::LastIndexAny;
        if (shape.end({0x20, 1, 8, 0x1d, 3})) return bind(op, i32, {chars});
        if (shape.end({0x20, 2, 8, 0x1d, 3, 8})) return bind(op, i32, {chars, i32});
        if (shape.end({0x20, 3, 8, 0x1d, 3, 8, 8})) return bind(op, i32, {chars, i32, i32});
    } else if (name == "Trim" || name == "TrimStart" || name == "TrimEnd") {
        if (shape.end({0x20, 1, 0x0e, 0x1d, 3})) {
            const auto op = name == "Trim" ? StringOp::Trim :
                name == "TrimStart" ? StringOp::TrimStart : StringOp::TrimEnd;
            return bind(op, string_type, {chars});
        }
    } else if (name == "Equals" && shape.end({0x20, 1, 2, 0x1c})) {
        return bind(StringOp::EqualsObject, i32, {{Kind::Object}});
    } else if (name == "Split") {
        if (shape.end({0x20, 1, 0x1d, 0x0e, 0x1d, 3})) return bind(StringOp::SplitChars, strings, {chars});
        if (shape.end({0x20, 2, 0x1d, 0x0e, 0x1d, 3, 8})) {
            return bind(StringOp::SplitChars, strings, {chars, i32});
        }
        if (shape.take({0x20, 1, 0x1d, 0x0e}) && span_of_char(shape, false) && shape.end()) {
            return bind(StringOp::SplitSpan, strings, {read_span});
        }
        for (uint8_t count : {uint8_t{2}, uint8_t{3}}) {
            auto cursor = request.shape;
            if (!cursor.take({0x20, count, 0x1d, 0x0e})) continue;
            const bool array = cursor.take({0x1d});
            const bool character = cursor.take({3});
            if (!character && !cursor.take({0x0e})) continue;
            if (count == 3 && !cursor.take({8})) continue;
            if (!cursor.take({0x11}) || !cursor.runtime("StringSplitOptions") || !cursor.end()) continue;
            const auto op = character ? (array ? StringOp::SplitChars : StringOp::SplitChar)
                                      : (array ? StringOp::SplitStrings : StringOp::SplitText);
            const auto first = character ? (array ? chars : i32) : (array ? strings : string_type);
            // Missing options and explicit options must remain distinguishable
            // from Split(char[], int) after stack type normalization.
            if (count == 2 && op == StringOp::SplitChars) return bind(StringOp::SplitCharsOptions, strings, {chars, i32});
            return bind(op, strings, count == 2 ? std::vector<Type>{first, i32}
                                               : std::vector<Type>{first, i32, i32});
        }
    } else if (name == "Format") {
        if (shape.end({0, 2, 0x0e, 0x0e, 0x1d, 0x1c})) {
            return bind(StringOp::FormatArray, string_type, {string_type, objects}, false);
        }
        if (shape.take({0, 3, 0x0e, 0x12}) && shape.runtime("IFormatProvider") &&
            shape.end({0x0e, 0x1d, 0x1c})) {
            return bind(StringOp::FormatArray, string_type, {null_type, string_type, objects}, false);
        }
    } else if (name == "Concat" || name == "Join") {
        const bool join = name == "Join";
        if (!join) {
            for (uint8_t n = 2; n <= 4; ++n) {
                auto cursor = request.shape;
                if (!cursor.take({0, n, 0x0e})) continue;
                for (uint8_t i = 0; i < n; ++i) {
                    if (!span_of_char(cursor, false)) return false;
                }
                if (cursor.end()) return bind(StringOp::ConcatSpans, string_type, std::vector<Type>(n, read_span), false);
            }
        }
        for (const uint8_t n : {uint8_t{1}, uint8_t{2}, uint8_t{4}}) {
            auto cursor = request.shape;
            if (join != (n != 1) || !cursor.take({0, n, 0x0e})) continue;
            const bool character = join && cursor.take({3});
            if (join && !character && !cursor.take({0x0e})) continue;
            if (cursor.end({0x1d, 0x1c}) && n != 4) {
                if (!join) return bind(StringOp::ConcatArray, string_type, {objects}, false);
                return bind(character ? StringOp::JoinChar : StringOp::JoinText, string_type,
                            {character ? i32 : string_type, objects}, false);
            }
            auto data = cursor;
            if (!data.take({0x1d, 0x0e})) {
                // Project IEnumerable<string> only when the caller supplies
                // a verified string array, preserving its enumeration order.
                if (character || n == 4 || !cursor.take({0x15, 0x12}) ||
                    !cursor.runtime("IEnumerable`1", "System.Collections.Generic") ||
                    !cursor.end({1, 0x0e})) continue;
            } else if (!(n == 4 ? data.end({8, 8}) : data.end())) continue;
            if (!join) return bind(StringOp::ConcatArray, string_type, {strings}, false);
            std::vector<Type> args{character ? i32 : string_type, strings};
            if (n == 4) args.insert(args.end(), 2, i32);
            return bind(character ? StringOp::JoinChar : StringOp::JoinText, string_type, std::move(args), false);
        }
    } else if (name == "Compare") {
        for (const uint8_t n : {uint8_t{4}, uint8_t{7}}) {
            auto cursor = request.shape;
            if (!cursor.take({0, n, 8})) continue;
            if (!(n == 4 ? cursor.take({0x0e, 0x0e}) : cursor.take({0x0e, 8, 0x0e, 8, 8}))) continue;
            if (!cursor.take({0x12}) || !cursor.runtime("CultureInfo", "System.Globalization") ||
                !cursor.take({0x11}) || !cursor.runtime("CompareOptions", "System.Globalization") || !cursor.end()) continue;
            std::vector<Type> args = n == 4 ? std::vector<Type>{string_type, string_type}
                                            : std::vector<Type>{string_type, i32, string_type, i32, i32};
            args.push_back(culture);
            args.push_back(i32);
            return bind(StringOp::CompareOptions, i32, std::move(args), false);
        }
    }
    return false;
}

// These are fixed-arity object overloads. Match the raw object tags exactly,
// then narrow what the verifier will allow to pass to the implementation.
bool fixed_arguments(const BindingRequest& request, Call& result) {
    const bool format = request.name == "Format";
    for (uint8_t n = 1; n <= 3; ++n) {
        for (uint8_t provider = 0; provider <= (format ? 1 : 0); ++provider) {
            auto shape = request.shape;
            const auto count = static_cast<uint8_t>(n + (format ? 1 : 0) + provider);
            if (!shape.take({0, count, 0x0e})) {
                continue;
            }
            if (provider && !(shape.take({0x12}) && shape.runtime("IFormatProvider"))) {
                continue;
            }
            if (format && !shape.take({0x0e})) {
                continue;
            }
            const bool exact = n == 1 ? shape.end({0x1c}) : n == 2 ? shape.end({0x1c, 0x1c})
                                                                  : shape.end({0x1c, 0x1c, 0x1c});
            if (!exact) {
                continue;
            }
            std::vector<Type> parameters(count, string_type);
            if (provider) {
                parameters.front() = null_type;
            }
            const auto op = !format ? Builtin::StringConcatObjects :
                provider ? Builtin::StringFormatProviderObjects : Builtin::StringFormatObjects;
            result = {{string_type, std::move(parameters), false}, string_type, request.token, op};
            return true;
        }
    }
    return false;
}

}  // namespace

bool bind_string_empty(const Module& module, uint32_t token, Call& result) {
    if ((token >> 24) != 10) return false;
    const auto row = token & 0xffffffu;
    const auto& tables = module.tables;
    if (!row || row > tables.count(10)) return false;
    const auto parent = tables.get(10, row, 0);
    if ((parent & 7u) == 1 && runtime_type(module, parent >> 3, "Boolean")) {
        const auto name = tables.string(tables.get(10, row, 1));
        if ((name != "TrueString" && name != "FalseString") ||
            !Shape(module, tables.blob(tables.get(10, row, 2))).end({6, 0x0e})) return false;
        result = {{string_type, {}, false}, string_type, token, Builtin::StringEmpty,
                  name == "TrueString" ? 1u : 2u};
        return true;
    }
    if ((parent & 7u) != 1 || !runtime_type(module, parent >> 3, "String") ||
        tables.string(tables.get(10, row, 1)) != "Empty" ||
        !Shape(module, tables.blob(tables.get(10, row, 2))).end({6, 0x0e})) return false;
    result = {{string_type, {}, false}, string_type, token, Builtin::StringEmpty};
    return true;
}

bool bind_strings(const BindingRequest& request, Call& result) {
    if (!request.instantiated && request.runtime_owner("StringNormalizationExtensions")) {
        auto shape = request.shape;
        const auto name = request.name;
        const auto bind = [&](StringOp op, Type type, std::vector<Type> args) {
            result = {{type, std::move(args), false}, {}, request.token, Builtin::StringExtra,
                      static_cast<uint32_t>(op)};
            return true;
        };
        const auto form = [](Shape cursor) {
            return cursor.take({0x11}) && cursor.runtime("NormalizationForm", "System.Text") && cursor.end();
        };
        if (name == "TryNormalize") {
            return shape.take({0, 4, 2}) && span_of_char(shape, false) && span_of_char(shape, true) &&
                   shape.take({0x10, 8}) && form(shape) &&
                   bind(StringOp::TryNormalize, i32, {{Kind::ReadOnlyCharSpan}, {Kind::CharSpan}, {Kind::ByRef}, i32});
        }
        if (name == "GetNormalizedLength") {
            return shape.take({0, 2, 8}) && span_of_char(shape, false) && form(shape) &&
                   bind(StringOp::NormalizedLength, i32, {{Kind::ReadOnlyCharSpan}, i32});
        }
        const bool test = name == "IsNormalized";
        if (!test && name != "Normalize") return false;
        const auto tag = static_cast<uint8_t>(test ? 2 : 14);
        const auto op = test ? StringOp::TestExtension : StringOp::NormalizeExtension;
        const auto type = test ? i32 : string_type;
        if (shape.end({0, 1, tag, 14})) return bind(op, type, {string_type});
        if (!shape.take({0, 2, tag})) return false;
        if (shape.take({14})) return form(shape) && bind(op, type, {string_type, i32});
        return test && span_of_char(shape, false) && form(shape) &&
               bind(op, type, {{Kind::ReadOnlyCharSpan}, i32});
    }
    if (request.runtime_owner("NumberFormatInfo", "System.Globalization")) return bind_invariant_info(request, result, true);
    if (request.runtime_owner("TextInfo", "System.Globalization")) return bind_invariant_info(request, result, false);
    if (!request.instantiated && request.runtime_owner("StringInfo", "System.Globalization")) {
        if (request.name == "ParseCombiningCharacters" && request.shape.end({0, 1, 0x1d, 8, 14})) {
            result = {{{Kind::Array}, {string_type}, false}, {}, request.token, Builtin::StringExtra,
                      static_cast<uint32_t>(StringOp::ElementStarts)};
            return true;
        }
        const bool length = request.name == "GetNextTextElementLength";
        if (!length && request.name != "GetNextTextElement") return false;
        auto shape = request.shape;
        const auto tag = static_cast<uint8_t>(length ? 8 : 14);
        std::vector<Type> args;
        if (shape.end({0, 1, tag, 14})) args = {string_type};
        else if (shape.end({0, 2, tag, 14, 8})) args = {string_type, i32};
        else if (length && shape.take({0, 1, 8}) && span_of_char(shape, false) && shape.end()) {
            args = {{Kind::ReadOnlyCharSpan}};
        } else return false;
        const auto op = length ? StringOp::NextElementLength : StringOp::NextElement;
        result = {{length ? i32 : string_type, std::move(args), false}, {}, request.token,
                  Builtin::StringExtra, static_cast<uint32_t>(op)};
        return true;
    }
    if (!request.instantiated && request.runtime_owner("CultureInfo", "System.Globalization") &&
        (request.name == "get_InvariantCulture" || request.name == "get_CurrentCulture")) {
        auto shape = request.shape;
        if (!shape.take({0, 0, 0x12}) || !shape.runtime("CultureInfo", "System.Globalization") || !shape.end()) return false;
        result = {{culture, {}, false}, culture, request.token, Builtin::StringExtra,
                  static_cast<uint32_t>(StringOp::Invariant)};
        return true;
    }
    if (request.runtime_owner("CultureInfo", "System.Globalization")) return bind_globalization(request, result, true);
    if (request.runtime_owner("CompareInfo", "System.Globalization")) return bind_globalization(request, result, false);
    if (request.runtime_owner("StringComparer")) return bind_comparer(request, result);
    if (!request.runtime_owner("String")) return false;
    if (request.instantiated) {
        if (request.method_arity != 1 || request.method_argument_tag != 0x0e) return false;
        auto cursor = request.shape;
        const bool join = request.name == "Join";
        if (!join && request.name != "Concat") return false;
        if (!cursor.take({0x10, 1, static_cast<uint8_t>(join ? 2 : 1), 0x0e})) return false;
        const bool character = join && cursor.take({3});
        if (join && !character && !cursor.take({0x0e})) return false;
        if (!cursor.take({0x15, 0x12}) || !cursor.runtime("IEnumerable`1", "System.Collections.Generic") ||
            !cursor.end({1, 0x1e, 0})) return false;
        const auto op = !join ? StringOp::ConcatArray : character ? StringOp::JoinChar : StringOp::JoinText;
        std::vector<Type> args;
        if (join) args.push_back(character ? i32 : string_type);
        args.push_back({Kind::StringArray});
        result = {{string_type, std::move(args), false}, string_type, request.token,
                  Builtin::StringExtra, static_cast<uint32_t>(op)};
        return true;
    }
    if (bind_culture(request, result) || bind_more(request, result)) return true;
    const auto name = request.name;
    const auto token = request.token;
    auto shape = request.shape;
    if (name == "Concat" || name == "Format") {
        return fixed_arguments(request, result);
    }
    if (name == ".ctor" && shape.end({0x20, 2, 1, 3, 8})) {
        result = {{{}, {i32, i32}, true}, string_type, token, Builtin::StringRepeatCtor};
    } else if (name == "Clone" && shape.end({0x20, 0, 0x1c})) {
        // String.Clone always returns the string receiver.
        result = {{string_type, {}, true}, string_type, token, Builtin::StringClone};
    } else if ((name == "ToUpperInvariant" || name == "ToLowerInvariant") &&
               shape.end({0x20, 0, 0x0e})) {
        const auto op = name == "ToUpperInvariant" ? Builtin::StringToUpperInvariant
                                                   : Builtin::StringToLowerInvariant;
        result = {{string_type, {}, true}, string_type, token, op};
    } else if (name == "GetTypeCode" && shape.take({0x20, 0, 0x11}) &&
               shape.runtime("TypeCode") && shape.end()) {
        result = {{i32, {}, true}, string_type, token, Builtin::StringGetTypeCode};
    } else if (name == "Copy" && shape.end({0, 1, 0x0e, 0x0e})) {
        result = {{string_type, {string_type}, false}, string_type, token, Builtin::StringCopy};
    } else if (name == "IndexOf" && shape.take({0x20, 2, 8, 3}) && comparison_type(shape)) {
        result = {{i32, {i32, i32}, true}, string_type, token, Builtin::StringIndexOfCharOrdinal};
    } else if (name == "Replace" && shape.take({0x20, 3, 0x0e, 0x0e, 0x0e}) && comparison_type(shape)) {
        result = {{string_type, {string_type, string_type, i32}, true}, string_type, token,
                  Builtin::StringReplaceOrdinal};
    } else if (name == "ReplaceLineEndings" && shape.end({0x20, 0, 0x0e})) {
        result = {{string_type, {}, true}, string_type, token, Builtin::StringReplaceLineEndings};
    } else if (name == "ReplaceLineEndings" && shape.end({0x20, 1, 0x0e, 0x0e})) {
        result = {{string_type, {string_type}, true}, string_type, token, Builtin::StringReplaceLineEndings};
    } else if (name == "ToString" && shape.take({0x20, 1, 0x0e, 0x12}) &&
               shape.runtime("IFormatProvider") && shape.end()) {
        result = {{string_type, {null_type}, true}, string_type, token, Builtin::StringToStringProvider};
    } else {
        return false;
    }
    return true;
}

}  // namespace novaclr::vm::typed
