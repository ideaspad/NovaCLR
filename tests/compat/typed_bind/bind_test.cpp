#include "vm/typed/plan.h"
#include "async_negative.h"

#include "bcl/net10/calendar.h"
#include "bcl/net10/integer.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/async_bind.h"
#include "vm/typed/async_machine.h"
#include "vm/typed/delegate_bind.h"
#include "vm/typed/diagnostic_metadata.h"
#include "vm/typed/dynamic_bind.h"
#include "vm/typed/exception_extra.h"
#include "vm/typed/field_ref.h"
#include "vm/typed/generic.h"
#include "vm/typed/linq.h"
#include "vm/typed/literal_catalog.h"
#include "vm/typed/member_query.h"
#include "vm/typed/memory_manager.h"
#include "vm/typed/network_option.h"
#include "vm/typed/observer.h"
#include "vm/typed/root_bind.h"
#include "vm/typed/runtime_helper.h"
#include "vm/typed/span_bind.h"
#include "vm/typed/throw_bind.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
#include <string_view>

namespace {
using namespace novaclr;
using namespace novaclr::vm::typed;

#define CHECK(test) do { if (!(test)) { \
    std::cerr << "binding failure at " << __LINE__ << ": " << #test << '\n'; \
    std::exit(1); } } while (false)

void rejected(const Module& module, uint32_t token, int32_t expected, uint32_t caller = 0,
              bool int_context = true) {
    try {
        bind_call(module, token, caller, int_context);
    } catch (const ir::Error& error) {
        if (error.status != expected) {
            std::cerr << "rejection mismatch for " << std::hex << token << std::dec << ": expected " << expected
                      << ", got " << error.status << " (" << error.reason << ")\n";
        }
        CHECK(error.status == expected);
        return;
    }
    std::cerr << "unexpected binding " << std::hex << token << '\n';
    std::exit(1);
}

void reject_byte(const Module& module, uint32_t token, size_t offset, uint8_t replacement,
                 uint32_t caller = 0, int32_t expected = 5) {
    auto copy = module.image.bytes;
    CHECK(copy.at(offset) != replacement);
    copy[offset] = replacement;
    const auto changed = metadata::parse_image(copy.data(), copy.size());
    const Module other(changed);
    rejected(other, token, expected, caller);
}

// Abs is resolved from the loaded CoreLib. The standalone native binder
// must reject the real MemberRef and each mismatched signature.
void check_abs_signature(const Module& module, uint32_t token, uint8_t tag) {
    const auto& tables = module.tables;
    const auto row = token & 0xffffffu;
    CHECK((token >> 24) == 10 && row && row <= tables.count(10));
    const auto parent = tables.get(10, row, 0);
    CHECK((parent & 7) == 1 && runtime_type(module, parent >> 3, "Math"));
    CHECK(tables.string(tables.get(10, row, 1)) == "Abs");
    const auto sig = tables.blob(tables.get(10, row, 2));
    CHECK(Shape(module, sig).end({0, 1, tag, tag}));
    reject_byte(module, token, sig.offset + 2, 5); // Byte result
    reject_byte(module, token, sig.offset + 3, 5); // Byte argument
}

void reject_index(const Module& module, uint32_t token, size_t offset, uint32_t replacement) {
    // These small Roslyn assemblies use two-byte table and heap indices.
    CHECK(replacement <= UINT16_MAX);
    auto bytes = module.image.bytes;
    bytes.at(offset) = static_cast<uint8_t>(replacement);
    bytes.at(offset + 1) = static_cast<uint8_t>(replacement >> 8);
    const auto changed = metadata::parse_image(bytes.data(), bytes.size());
    rejected(Module(changed), token, 5);
}

void check_byte_indexer(const Module& module, uint32_t token, metadata::FileRange owner,
                        metadata::FileRange sig, bool read_only) {
    auto copy = module.image.bytes;
    CHECK(copy.at(owner.offset + owner.size - 1) == 8);
    copy[owner.offset + owner.size - 1] = 5; // byte rather than Int32
    const auto image = metadata::parse_image(copy.data(), copy.size());
    const auto call = bind_call(Module(image), token);
    CHECK(call.builtin == Builtin::Binary && call.signature.result.kind == Kind::ByteAddress);
    CHECK(call.owner.kind == (read_only ? Kind::ReadOnlyByteSpan : Kind::ByteSpan));
    CHECK(call.signature.instance && call.signature.parameters == std::vector<Type>(1, Type{Kind::I32}));

    // Replace the entire short signature with a well-formed but different
    // overload. ReadOnlySpan requires modreq(InAttribute); Span returns ref !0.
    const std::vector<uint8_t> wrong = read_only ? std::vector<uint8_t>{0x20, 1, 0x10, 0x13, 0, 8}
                                                 : std::vector<uint8_t>{0x20, 1, 0x13, 0, 8};
    CHECK(sig.size < 0x80 && copy.at(sig.offset - 1) == sig.size && wrong.size() < sig.size);
    copy[sig.offset - 1] = static_cast<uint8_t>(wrong.size());
    std::copy(wrong.begin(), wrong.end(), copy.data() + sig.offset);
    const auto malformed = metadata::parse_image(copy.data(), copy.size());
    rejected(Module(malformed), token, 5);
}

void check_extended(const Call& call) {
    const auto& signature = call.signature;
    const auto& args = signature.parameters;
    const auto result = signature.result.kind;
    switch (call.builtin) {
    case Builtin::StringConcat:
        CHECK(!signature.instance && result == Kind::String && args.size() >= 2 && args.size() <= 4);
        CHECK(args == std::vector<Type>(args.size(), Type{Kind::String}));
        break;
    case Builtin::StringInstanceEquals:
    case Builtin::StringContainsChar:
        CHECK(signature.instance && call.owner.kind == Kind::String && result == Kind::I32);
        CHECK(args.size() == 1 && args[0].kind == (call.builtin == Builtin::StringContainsChar ? Kind::I32 : Kind::String));
        break;
    case Builtin::StringStartsWith:
    case Builtin::StringEndsWith:
    case Builtin::StringContainsOrdinal:
        CHECK(signature.instance && call.owner.kind == Kind::String && result == Kind::I32);
        CHECK(args.size() == 2 && args[0].kind == Kind::String && args[1].kind == Kind::I32);
        break;
    case Builtin::StringCompare:
    case Builtin::StringCompareOrdinal: {
        CHECK(!signature.instance && call.owner.kind == Kind::String && result == Kind::I32);
        const bool explicit_comparison = call.builtin == Builtin::StringCompare;
        CHECK(explicit_comparison ? args.size() == 3 || args.size() == 6 : args.size() == 5);
        for (size_t i = 0; i < args.size(); ++i) {
            const bool text = i == 0 || i == (args.size() <= 3 ? 1u : 2u);
            CHECK(args[i].kind == (text ? Kind::String : Kind::I32));
        }
        break;
    }
    case Builtin::StringStartsWithChar:
    case Builtin::StringEndsWithChar:
    case Builtin::StringContainsCharOrdinal:
        CHECK(signature.instance && call.owner.kind == Kind::String && result == Kind::I32);
        CHECK(args == std::vector<Type>(call.builtin == Builtin::StringContainsCharOrdinal ? 2 : 1, Type{Kind::I32}));
        break;
    case Builtin::StringEqualsOrdinal:
        CHECK(call.owner.kind == Kind::String && result == Kind::I32);
        CHECK(args.size() == (signature.instance ? 2u : 3u) && args.back().kind == Kind::I32);
        CHECK(args.front().kind == Kind::String && (signature.instance || args[1].kind == Kind::String));
        break;
    case Builtin::StringLastIndexOfString:
    case Builtin::StringIndexOfString:
        CHECK(signature.instance && call.owner.kind == Kind::String && result == Kind::I32);
        CHECK(args.size() >= 2 && args.size() <= 4 && args.front().kind == Kind::String);
        for (size_t i = 1; i < args.size(); ++i) CHECK(args[i].kind == Kind::I32);
        break;
    case Builtin::StringIndexOf:
    case Builtin::StringLastIndexOf:
        CHECK(signature.instance && call.owner.kind == Kind::String && result == Kind::I32);
        CHECK(args == std::vector<Type>(1, Type{Kind::I32}));
        break;
    case Builtin::StringReplace:
    case Builtin::StringReplaceChar:
        CHECK(signature.instance && call.owner.kind == Kind::String && result == Kind::String);
        CHECK(args == std::vector<Type>(2, Type{call.builtin == Builtin::StringReplace ? Kind::String : Kind::I32}));
        break;
    case Builtin::StringToString:
        CHECK(signature.instance && call.owner.kind == Kind::String && result == Kind::String && args.empty());
        break;
    case Builtin::StringInsert:
        CHECK(signature.instance && call.owner.kind == Kind::String && result == Kind::String);
        CHECK(args.size() == 2 && args[0].kind == Kind::I32 && args[1].kind == Kind::String);
        break;
    case Builtin::StringRemove:
    case Builtin::StringPadLeft:
    case Builtin::StringPadRight:
        CHECK(signature.instance && call.owner.kind == Kind::String && result == Kind::String);
        CHECK((args.size() == 1 || args.size() == 2) && args == std::vector<Type>(args.size(), Type{Kind::I32}));
        break;
    case Builtin::StringTrim:
    case Builtin::StringTrimStart:
    case Builtin::StringTrimEnd:
        CHECK(signature.instance && call.owner.kind == Kind::String && result == Kind::String);
        CHECK(args.size() <= 1 && args == std::vector<Type>(args.size(), Type{Kind::I32}));
        break;
    case Builtin::DelegateGetInvocationList:
        CHECK(signature.instance && call.owner.kind == Kind::Delegate && args.empty());
        CHECK(signature.result == Type{Kind::DelegateArray});
        break;
    case Builtin::DelegateCombineArray:
        CHECK(!signature.instance && call.owner.kind == Kind::Delegate && signature.result == call.owner);
        CHECK(args == std::vector<Type>(1, Type{Kind::DelegateArray}));
        break;
    case Builtin::DelegateClone:
        CHECK(signature.instance && call.owner.kind == Kind::Delegate && args.empty() && result == Kind::Object);
        break;
    case Builtin::SpanPointerCtor:
        CHECK(signature.instance && result == Kind::Void && args.size() == 2);
        CHECK(call.owner.kind == Kind::Span || call.owner.kind == Kind::ReadOnlySpan);
        CHECK(args[0].kind == Kind::StackPtr && args[1].kind == Kind::I32);
        break;
    case Builtin::DelegateTarget:
    case Builtin::DelegateHasSingleTarget:
        CHECK(signature.instance && call.owner.kind == Kind::Delegate && args.empty());
        CHECK(result == (call.builtin == Builtin::DelegateTarget ? Kind::Object : Kind::I32));
        break;
    case Builtin::ObjectEquals:
    case Builtin::ObjectStaticEquals:
    case Builtin::ObjectReferenceEquals:
        CHECK(signature.instance == (call.builtin == Builtin::ObjectEquals));
        CHECK(call.owner == Type{Kind::Object} && result == Kind::I32);
        CHECK(args == std::vector<Type>(signature.instance ? 1 : 2, Type{Kind::Object}));
        break;
    case Builtin::ObjectMemberwiseClone:
        CHECK(signature.instance && args.empty() && call.owner == Type{Kind::Object});
        CHECK(signature.result == call.owner);
        break;
    case Builtin::ExceptionMessage:
    case Builtin::ExceptionHResult:
    case Builtin::ExceptionInner:
    case Builtin::ExceptionBase:
        CHECK(signature.instance && args.empty() && call.owner.kind == Kind::Exception);
        CHECK((call.owner.token >> 24) == 1);
        if (call.builtin == Builtin::ExceptionMessage) CHECK(result == Kind::String);
        else if (call.builtin == Builtin::ExceptionHResult) CHECK(result == Kind::I32);
        else CHECK(signature.result == call.owner);
        break;
    case Builtin::TypedReferenceEquals:
    case Builtin::TypedReferenceHashCode:
        CHECK(signature.instance && call.owner == Type{Kind::TypedRef} && result == Kind::I32);
        CHECK(args == std::vector<Type>(call.builtin == Builtin::TypedReferenceEquals ? 1 : 0, Type{Kind::Object}));
        break;
    case Builtin::TypedReferenceToObject:
    case Builtin::TypedReferenceGetTargetType:
    case Builtin::TypedReferenceTargetTypeToken:
    case Builtin::TypeGetTypeFromHandle:
        CHECK(!signature.instance && args.size() == 1);
        CHECK(args.front().kind == (call.builtin == Builtin::TypeGetTypeFromHandle ? Kind::TypeHandle : Kind::TypedRef));
        if (call.builtin == Builtin::TypedReferenceToObject) CHECK(result == Kind::Object);
        else if (call.builtin == Builtin::TypedReferenceTargetTypeToken) CHECK(result == Kind::TypeHandle);
        else CHECK(result == Kind::RuntimeType);
        break;
    case Builtin::TypedReferenceSet:
        CHECK(!signature.instance && result == Kind::Void && args.size() == 2);
        CHECK(args[0].kind == Kind::TypedRef && args[1].kind == Kind::Object);
        break;
    case Builtin::Combine:
    case Builtin::Remove:
    case Builtin::RemoveAll:
        CHECK(!signature.instance && call.owner.kind == Kind::Delegate && signature.result == call.owner);
        CHECK(args == std::vector<Type>(2, Type{Kind::Delegate}));
        break;
    case Builtin::ArrayCopy:
    case Builtin::ArrayReverse:
    case Builtin::ArrayClear: {
        CHECK(!signature.instance && result == Kind::Void && call.owner.kind == Kind::Array);
        const bool copy = call.builtin == Builtin::ArrayCopy;
        CHECK(copy ? args.size() == 3 || args.size() == 5 : args.size() == 1 || args.size() == 3);
        for (size_t i = 0; i < args.size(); ++i) {
            const bool array_arg = !i || (copy && i == args.size() / 2);
            const auto array_kind = call.builtin == Builtin::ArrayClear ? Kind::SystemArray : Kind::Array;
            CHECK(args[i].kind == (array_arg ? array_kind : Kind::I32));
        }
        break;
    }
    default: break;
    }
}

void check_calendar(const Module& module, uint32_t row, std::string_view name, const Call& call) {
    using Op = bcl::CalendarOp;
    const auto op = static_cast<Op>(call.id);
    CHECK(!call.signature.instance && call.signature.result.kind == Kind::I32);
    CHECK(call.signature.parameters == std::vector<Type>(op == Op::DaysInMonth ? 2 : 1, Type{Kind::I32}));
    CHECK((name == "IsLeapYear" && op == Op::IsLeapYear) ||
          (name == "DaysInMonth" && op == Op::DaysInMonth) ||
          (name == "GetWeeksInYear" && op == Op::GetWeeksInYear));

    // Swap MemberRef signatures without editing interned blobs. IsLeapYear
    // and GetWeeksInYear differ only in the raw Boolean versus Int32 result.
    const auto& tables = module.tables;
    const auto wrong = op == Op::IsLeapYear ? "GetWeeksInYear" : "IsLeapYear";
    uint32_t signature = 0;
    for (uint32_t i = 1; i <= tables.count(10); ++i) {
        if (tables.string(tables.get(10, i, 1)) == wrong) signature = tables.get(10, i, 2);
    }
    CHECK(signature);
    reject_index(module, call.method, tables.offset(10, row, 2), signature);
    const uint32_t type = tables.get(10, row, 0) >> 3;
    const uint32_t scope = tables.get(1, type, 0) >> 2;
    reject_byte(module, call.method, tables.offset(35, scope, 0), 9);

    int32_t result = -1;
    for (int32_t year : {1, 4, 100, 400, 1900, 2000, 2015, 2020, 2021, 9999}) {
        const int32_t args[] = {year, 2};
        CHECK(bcl::calendar_call(op, args, result) == nullptr);
        const bool leap = year == 4 || year == 400 || year == 2000 || year == 2020;
        if (op == Op::IsLeapYear) CHECK(result == (leap ? 1 : 0));
        if (op == Op::DaysInMonth) CHECK(result == (leap ? 29 : 28));
        if (op == Op::GetWeeksInYear) CHECK(result == (year == 4 || year == 2015 || year == 2020 ? 53 : 52));
    }
    result = -1;
    for (int32_t invalid : {INT32_MIN, -1, 0, 10000, INT32_MAX}) {
        const int32_t args[] = {invalid, 1};
        const auto error = bcl::calendar_call(op, args, result);
        CHECK(error && std::string_view(error) == "System.ArgumentOutOfRangeException" && result == -1);
    }
    if (op == Op::DaysInMonth) {
        for (int32_t month : {INT32_MIN, 0, 13, INT32_MAX}) {
            const int32_t args[] = {2000, month};
            const auto error = bcl::calendar_call(op, args, result);
            CHECK(error && std::string_view(error) == "System.ArgumentOutOfRangeException" && result == -1);
        }
    }
}

struct LinqChecks {
    std::map<LinqOp, unsigned> hits;
    std::set<LinqOp> extended;

    bool check(const Module& module, uint32_t token, uint32_t member) {
        const auto& t = module.tables;
        const auto& bytes = module.image.bytes;
        const auto parent = t.get(10, member, 0);
        const uint32_t type = parent >> 3;
        if ((parent & 7) != 1 || t.string(t.get(1, type, 1)) != "Enumerable") return false;
        const auto name = t.string(t.get(10, member, 1));
        const auto sig = t.blob(t.get(10, member, 2));
        const bool generic = bytes[sig.offset] == 0x10;
        if (generic && (token >> 24) == 10) {
            rejected(module, token, 5); // the open MemberRef cannot be called
            return true;
        }
        const bool extra = generic && bytes[sig.offset + 2] > 1;
        const bool index = name == "ElementAt" || name == "ElementAtOrDefault";
        const auto last = bytes[sig.offset + sig.size - 1];
        const bool long_sum = name == "Sum" && !generic && bytes[sig.offset + 2] == 0x0a;
        if (extra && (name == "Any" || name == "Min" || name == "Max" ||
                       (name == "Contains" && bytes[sig.offset + 2] == 3) ||
                       (name == "FirstOrDefault" && last == 2) || (index && last != 8))) {
            const std::map<std::string_view, LinqOp> overloads = {
                {"Any", LinqOp::AnyMatch}, {"Min", LinqOp::Min}, {"Max", LinqOp::MaxSelect},
                {"Contains", LinqOp::Contains}, {"FirstOrDefault", LinqOp::FirstMatchOrDefault},
                {"ElementAt", LinqOp::ElementAt}, {"ElementAtOrDefault", LinqOp::ElementAtOrDefault}
            };
            const auto call = bind_call(module, token);
            CHECK(call.builtin == Builtin::LinqArray && call.id == static_cast<uint32_t>(overloads.at(name)));
            const auto& args = call.signature.parameters;
            CHECK(!call.signature.instance && args.size() == bytes[sig.offset + 2]);
            CHECK(args.front().kind == Kind::IntEnumerable && call.signature.result.kind == Kind::I32);
            if (index) CHECK(args.back().kind == Kind::IndexValue);
            else if (name == "Min" || name == "Contains") CHECK(args.back().kind == Kind::Null);
            else CHECK(args.back().kind == Kind::Null || args.back().kind == Kind::Delegate);
            CHECK(extended.insert(overloads.at(name)).second);
            const auto spec = t.blob(t.get(43, token & 0xffffff, 1));
            reject_byte(module, token, spec.offset + 2, 9);
            return true;
        }
        const std::map<std::string_view, LinqOp> expected = {
            {"First", LinqOp::First}, {"Last", LinqOp::Last}, {"Single", LinqOp::Single},
            {"Count", LinqOp::Count}, {"LongCount", LinqOp::LongCount}, {"Any", LinqOp::Any}, {"Sum", LinqOp::Sum},
            {"FirstOrDefault", LinqOp::FirstOrDefault}, {"LastOrDefault", LinqOp::LastOrDefault},
            {"SingleOrDefault", LinqOp::SingleOrDefault}, {"Contains", LinqOp::Contains},
            {"ElementAt", LinqOp::ElementAt}, {"ElementAtOrDefault", LinqOp::ElementAtOrDefault},
            {"Min", LinqOp::Min}, {"Max", LinqOp::Max}
        };
        const auto call = bind_call(module, token);
        CHECK(call.builtin == Builtin::LinqArray && call.method == (0x0a000000 | member));
        CHECK(!call.signature.instance && call.signature.result.kind ==
              (name == "LongCount" || long_sum ? Kind::I64 : Kind::I32));
        CHECK(call.signature.parameters.size() == (extra ? 2u : 1u));
        CHECK(call.signature.parameters.front().kind == (long_sum ? Kind::LongArray : Kind::IntEnumerable));
        if (extra) CHECK(call.signature.parameters.back().kind == Kind::I32);
        CHECK(expected.count(name));
        const auto op = long_sum ? LinqOp::LongSum : expected.at(name);
        CHECK(call.id == static_cast<uint32_t>(op));
        ++hits[op];
        CHECK(generic || name == "Sum" || name == "Min" || name == "Max");
        if (generic) {
            const auto args = t.blob(t.get(43, token & 0xffffff, 1));
            CHECK(args.size == 3 && bytes[args.offset + 2] == 8);
            reject_byte(module, token, args.offset + 2, 9); // UInt32 MethodSpec
            const size_t end = sig.offset + sig.size;
            if (index) reject_byte(module, token, end - 1, 9); // UInt32 index
            const size_t second = !extra ? 0 : index ? 1 : 2;
            reject_byte(module, token, end - second - 2, 0x13); // !0 instead of !!0 in IEnumerable
            if (extra && !index) reject_byte(module, token, end - 2, 0x13); // wrong value type variable
            if (name == "Any" || name == "Count") {
                reject_byte(module, token, sig.offset + 3, name == "Any" ? 8 : 2);
            }
        } else {
            reject_byte(module, token, sig.offset + sig.size - 1, 9); // IEnumerable<uint>
            if (long_sum) reject_byte(module, token, sig.offset + 2, 8); // Int32 result for Int64 input
        }
        if (name == "First" || name == "Sum") {
            const auto scope = t.get(1, type, 0);
            const auto assembly = scope >> 2;
            const auto key = t.blob(t.get(35, assembly, 5));
            reject_byte(module, token, t.offset(35, assembly, 0), 9);
            reject_byte(module, token, t.offset(35, assembly, 4), 2);
            reject_byte(module, token, key.offset, bytes[key.offset] ^ 1);
            uint32_t sequence = 0;
            for (uint32_t i = 1; i <= t.count(1); ++i) {
                if (t.string(t.get(1, i, 1)) == "IEnumerable`1") sequence = i;
            }
            CHECK(sequence);
            reject_index(module, token, t.offset(1, type, 0), t.get(1, sequence, 0));
            reject_index(module, token, t.offset(1, sequence, 0), scope);
        }
        return true;
    }
};

struct ThrowChecks {
    unsigned comparisons = 0, signed_checks = 0, equalities = 0, references = 0, pointers = 0;
    unsigned empty = 0, whitespace = 0;

    bool check(const Module& module, uint32_t token, uint32_t member) {
        const auto& t = module.tables;
        const auto name = t.string(t.get(10, member, 1));
        if (name.substr(0, 7) != "ThrowIf") return false;
        const auto sig = t.blob(t.get(10, member, 2));
        const auto& bytes = module.image.bytes;
        const bool generic = bytes.at(sig.offset) == 0x10;
        if (generic && (token >> 24) == 10) {
            rejected(module, token, 5);
            return true;
        }
        if (name == "ThrowIfNullOrEmpty" || name == "ThrowIfNullOrWhiteSpace") {
            const auto parent = t.get(10, member, 0);
            CHECK((parent & 7) == 1 && t.string(t.get(1, parent >> 3, 1)) == "ArgumentException");
            const auto begin = bytes.data() + sig.offset;
            CHECK(std::vector<uint8_t>(begin, begin + sig.size) == std::vector<uint8_t>({0, 2, 1, 14, 14}));
            rejected(module, token, 5);
            reject_byte(module, token, sig.offset + 3, 8);
            reject_byte(module, token, sig.offset + 4, 0x1c);
            const auto scope = t.get(1, parent >> 3, 0);
            CHECK((scope & 3) == 2);
            reject_byte(module, token, t.offset(35, scope >> 2, 0), 9);
            if (name == "ThrowIfNullOrEmpty") ++empty;
            else ++whitespace;
            return true;
        }
        if (generic) {
            const bool unary = name == "ThrowIfNegative" || name == "ThrowIfNegativeOrZero" || name == "ThrowIfZero";
            const auto spec = t.blob(t.get(43, token & 0xffffff, 1));
            const auto begin = bytes.data() + sig.offset;
            const auto expected = unary ? std::vector<uint8_t>{0x10, 1, 2, 1, 0x1e, 0, 14}
                                        : std::vector<uint8_t>{0x10, 1, 3, 1, 0x1e, 0, 0x1e, 0, 14};
            CHECK(std::vector<uint8_t>(begin, begin + sig.size) == expected);
            CHECK(spec.size == 3 && bytes.at(spec.offset) == 10 && bytes.at(spec.offset + 1) == 1 &&
                  bytes.at(spec.offset + 2) == 8);
            // None of the four integer closures may use standalone dispatch.
            for (uint8_t tag = 9; tag <= 11; ++tag) reject_byte(module, token, spec.offset + 2, tag);
            reject_byte(module, token, sig.offset + 4, 0x13); // !0 instead of !!0
            if (!unary) reject_byte(module, token, sig.offset + 6, 0x13);
            const auto parent = t.get(10, member, 0);
            CHECK((parent & 7) == 1 && t.string(t.get(1, parent >> 3, 1)) == "ArgumentOutOfRangeException");
            const bool equality = name == "ThrowIfEqual" || name == "ThrowIfNotEqual";
            CHECK(unary || equality || name == "ThrowIfGreaterThan" || name == "ThrowIfGreaterThanOrEqual" ||
                  name == "ThrowIfLessThan" || name == "ThrowIfLessThanOrEqual");
            rejected(module, token, 5);
            reject_byte(module, token, sig.offset + sig.size - 1, 0x1c);
            const auto scope = t.get(1, parent >> 3, 0);
            CHECK((scope & 3) == 2);
            reject_byte(module, token, t.offset(35, scope >> 2, 0), 9);
            if (unary) ++signed_checks;
            else if (equality) ++equalities;
            else ++comparisons;
            return true;
        }
        const auto call = bind_call(module, token);
        const auto& args = call.signature.parameters;
        CHECK(call.builtin == Builtin::ThrowHelper && call.method == (0x0a000000 | member) && !call.id);
        CHECK(!call.signature.instance && call.signature.result.kind == Kind::Void);
        CHECK(args.size() == 2 && args.back().kind == Kind::String);
        if (name == "ThrowIfNull" && bytes.at(sig.offset + 3) == 0x0f) {
            CHECK(args.size() == 2 && args.front().kind == Kind::StackPtr);
            reject_byte(module, token, sig.offset + 4, 8); // int* cannot stand in for void*
            ++pointers;
        } else {
            CHECK(name == "ThrowIfNull" && args.size() == 2 && args.front().kind == Kind::Object);
            reject_byte(module, token, sig.offset + 3, 8);
            ++references;
        }
        reject_byte(module, token, sig.offset + sig.size - 1, 0x1c); // parameter name must be String
        const auto parent = t.get(10, member, 0);
        const auto scope = t.get(1, parent >> 3, 0);
        CHECK((parent & 7) == 1 && (scope & 3) == 2);
        reject_byte(module, token, t.offset(35, scope >> 2, 0), 9);
        return true;
    }
};

struct GenericExtensions {
    std::map<Builtin, unsigned> arities;

    bool check(const Module& module, uint32_t token, uint32_t member) {
        const auto& t = module.tables;
        const auto& bytes = module.image.bytes;
        const auto parent = t.get(10, member, 0);
        if ((parent & 7u) != 1) return false;
        const auto owner = t.string(t.get(1, parent >> 3, 1));
        const auto name = t.string(t.get(10, member, 1));
        const bool tuple = name == "Create" && owner == "Tuple";
        if (!tuple && !(name == "Sort" && (owner == "Array" || owner == "MemoryExtensions"))) return false;
        if ((token >> 24) == 10) {
            rejected(module, token, 5); // open MemberRef
            return true;
        }
        const auto call = bind_call(module, token);
        const auto spec = t.blob(t.get(43, token & 0xffffff, 1));
        const auto declaration = t.blob(t.get(10, member, 2));
        const auto n = bytes.at(spec.offset + 1);
        CHECK((n == 1 || n == 2 || (tuple && n == 8)) && spec.size == 2u + n);
        CHECK(bytes.at(declaration.offset + 1) == n);
        const auto expected = tuple ? Builtin::TupleCreate :
                              owner == "Array" ? Builtin::ArrayExtension : Builtin::SpanOperation;
        CHECK(call.builtin == expected && call.method == (0x0a000000 | member));
        CHECK(!call.signature.instance && call.signature.result.kind == (tuple ? Kind::Tuple : Kind::Void));
        const auto kind = tuple ? Kind::I32 : owner == "Array" ? Kind::Array : Kind::Span;
        CHECK(call.signature.parameters == std::vector<Type>(n, Type{kind}));
        const auto bit = 1u << (n - 1);
        CHECK(!(arities[expected] & bit));
        arities[expected] |= bit;
        for (unsigned i = 0; i < n; ++i) {
            CHECK(bytes.at(spec.offset + 2 + i) == 8);
            reject_byte(module, token, spec.offset + 2 + i, 9); // every argument must be signed I4
        }
        if (n == 2) {
            // Arity and the substituted types still match. The second
            // argument must refer to !!1, even when both instantiate to I4.
            const auto end = declaration.offset + declaration.size;
            CHECK(bytes.at(end - 2) == 0x1e && bytes.at(end - 1) == 1);
            reject_byte(module, token, end - 1, 0);
        }
        if (n == 8) {
            // The TRest member is a nested Tuple<!!7>. Reject an earlier
            // generic parameter even if both are closed to the same Int32.
            const auto rest = declaration.offset + declaration.size - 2 * n - 1;
            CHECK(bytes.at(rest - 1) == 0x1e && bytes.at(rest) == 7);
            reject_byte(module, token, rest, 6);
        }
        const auto scope = t.get(1, parent >> 3, 0);
        CHECK((scope & 3) == 2);
        reject_byte(module, token, t.offset(35, scope >> 2, 0), 9);
        return true;
    }
};

void check_exceptions(const Module& module) {
    const auto& tables = module.tables;
    std::map<std::string_view, const metadata::Method*> constructors;
    uint32_t factory = 0, nested_factory = 0;
    for (const auto& m : module.image.methods) {
        const auto owner = module.owners.at(m.token);
        const auto name = tables.string(tables.get(2, owner & 0xffffff, 1));
        if (m.name == ".ctor") constructors[name] = &m;
        if (name == "PrivateFailure" && m.name == "Create") factory = m.token;
        if (name == "FailureOwner" && m.name == "NestedFactory") nested_factory = m.token;
    }
    CHECK(factory && nested_factory);
    const auto& base = *constructors.at("LocalFailure");
    const auto& leaf = *constructors.at("LeafFailure");
    const auto& field = *constructors.at("FieldFailure");
    const auto& hidden = *constructors.at("PrivateFailure");
    const auto& direct = *constructors.at("InternalFailure");
    const auto& nested = *constructors.at("NestedFailure");
    CHECK(bind_call(module, nested.token, nested_factory).builtin == Builtin::ExceptionCtor);
    rejected(module, nested.token, 5, factory);
    for (const auto* ctor : {&leaf, &direct, &hidden, &field}) {
        const auto call = bind_call(module, ctor->token, factory);
        CHECK(call.builtin == Builtin::ExceptionCtor && call.method == ctor->token);
        CHECK(call.owner.kind == Kind::Exception && call.owner.token == module.owners.at(ctor->token));
        CHECK(call.signature.instance && call.signature.result.kind == Kind::Void && call.signature.parameters.empty());
    }
    // Check the whole chain, including a protected base of an otherwise valid leaf.
    rejected(module, hidden.token, 5, leaf.token);
    rejected(module, base.token, 5, leaf.token);
    // FieldFailure has a plain forwarding constructor. Its one public
    // instance Int32 field is zero-initialized by the exception allocator.
    const auto type = module.owners.at(field.token) & 0xffffff;
    const auto field_row = tables.get(2, type, 4);
    CHECK(field_row && field_row <= tables.count(4) && tables.get(4, field_row, 0) == 6);
    CHECK(tables.string(tables.get(4, field_row, 1)) == "DataValue");
    const auto field_sig = tables.blob(tables.get(4, field_row, 2));
    CHECK(Shape(module, field_sig).end({6, 8}));
    const auto flags = tables.offset(4, field_row, 0);
    reject_byte(module, field.token, flags, 1, factory); // private
    reject_byte(module, field.token, flags, 0x16, factory); // static
    reject_byte(module, field.token, flags, 0x26, factory); // initonly
    reject_byte(module, field.token, field_sig.offset + 1, 9, factory); // UInt32
    reject_byte(module, field.token, field_sig.offset + 1, 0x0e, factory); // String
    for (const char* name : {"InitializerFailure", "SideEffectFailure", "ParameterFailure"}) {
        rejected(module, constructors.at(name)->token, 5, factory);
    }
    const auto access = tables.offset(6, base.token & 0xffffff, 2);
    reject_byte(module, leaf.token, access, 0x81); // inaccessible private base constructor
    reject_byte(module, leaf.token, access, 0x81, base.token); // the immediate caller is still the child
    reject_byte(module, leaf.token, base.il_offset + 6, 0); // missing ret in ancestor
    reject_byte(module, leaf.token, leaf.il_offset + 1, 0x6f); // callvirt in place of call
    reject_index(module, leaf.token, leaf.il_offset + 2, direct.token & 0xffffff); // sibling constructor
    const auto& bytes = module.image.bytes;
    const auto wrong = bytes[direct.il_offset + 2] | (uint32_t{bytes[direct.il_offset + 3]} << 8);
    reject_index(module, leaf.token, base.il_offset + 2, wrong); // wrong BCL parent
    const auto parent = tables.get(10, metadata::ByteReader(bytes).read32(base.il_offset + 2) & 0xffffff, 0);
    uint32_t message_ctor = 0;
    for (uint32_t row = 1; row <= tables.count(10); ++row) {
        if (tables.get(10, row, 0) != parent ||
            tables.string(tables.get(10, row, 1)) != ".ctor") continue;
        const auto blob = tables.blob(tables.get(10, row, 2));
        if (blob.size == 4 && bytes[blob.offset + 3] == 0x0e) message_ctor = row;
    }
    CHECK(message_ctor);
    reject_index(module, leaf.token, base.il_offset + 2, message_ctor); // arity mismatch in ancestor
}

void check_literals(const Module& module) {
    const auto& t = module.tables;
    uint32_t token = 0;
    for (uint32_t row = 1; row <= t.count(1); ++row) {
        if (runtime_type(module, row, "StringComparison")) token = 0x01000000u | row;
    }
    CHECK(token && literal_type(module, token));
    LiteralField field;
    CHECK(lookup_literal_field(module, token, "OrdinalIgnoreCase", field));
    CHECK(field.kind == LiteralKind::Int32Enum && field.bits == 5 && field.type_token == token);
    CHECK(!lookup_literal_field(module, token, "ordinalignorecase", field));
    CHECK(!lookup_literal_field(module, token, "RemoveEmptyEntries", field));
    CHECK(!lookup_literal_field(module, token ^ 0x03000000u, "OrdinalIgnoreCase", field));
    std::vector<LiteralField> fields;
    CHECK(literal_fields(module, token, fields) && fields.size() == 6);
    Plan plan;
    plan.literal_types.insert(token);
    prepare_field_refs(module, plan);
    FieldRefs refs;
    CHECK(!refs.lookup(plan, token, u"ordinalignorecase"));
    const auto ordinal = refs.lookup(plan, token, u"OrdinalIgnoreCase");
    CHECK(ordinal && plan.field_constants.at(ordinal).second == 5);
    CHECK(plan.field_enum_types.at(ordinal) == token);
    CHECK(field_detail(plan, ordinal, FieldDetail::Attributes) == 0x8056);
    CHECK(field_detail(plan, ordinal, FieldDetail::IsLiteral) == 1);
    CHECK(field_detail(plan, ordinal, FieldDetail::IsStatic) == 1);
    CHECK(field_detail(plan, ordinal, FieldDetail::IsInitOnly) == 0);
}

// Public Char + Int32 range signatures belong to linked CoreLib IL. Keep
// the single-character overloads as independent native binding controls.
struct CharSearchRefs {
    std::set<std::pair<bool, unsigned>> seen;

    bool check(const Module& module, uint32_t row) {
        const auto& tables = module.tables;
        const auto name = tables.string(tables.get(10, row, 1));
        if (name != "IndexOf" && name != "LastIndexOf") return false;
        const auto parent = tables.get(10, row, 0);
        if ((parent & 7) != 1 || !runtime_type(module, parent >> 3, "String")) return false;
        const auto sig = tables.blob(tables.get(10, row, 2));
        const auto shape = Shape(module, sig);
        if (!shape.end({0x20, 1, 8, 3}) && !shape.end({0x20, 2, 8, 3, 8}) &&
            !shape.end({0x20, 3, 8, 3, 8, 8})) return false;
        const auto token = 0x0a000000u | row;
        const unsigned count = module.image.bytes.at(sig.offset + 1);
        CHECK(seen.emplace(name == "LastIndexOf", count).second);
        if (count == 1) {
            const auto call = bind_call(module, token);
            CHECK(call.builtin == (name == "IndexOf" ? Builtin::StringIndexOf : Builtin::StringLastIndexOf));
            check_extended(call);
        } else {
            rejected(module, token, 5);
            for (unsigned i = 1; i < count; ++i)
                reject_byte(module, token, sig.offset + 3 + i, 9); // UInt32 in place of an Int32 bound
        }
        reject_byte(module, token, sig.offset + 3, 7); // UInt16 is not Char
        return count > 1;
    }
};

void verify(const char* path, bool extended, bool ranges_only = false) {
    std::ifstream file(path, std::ios::binary);
    CHECK(file.good());
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    const Module module(image);
    CharSearchRefs char_search;
    if (ranges_only) {
        for (uint32_t row = 1; row <= module.tables.count(10); ++row) char_search.check(module, row);
        CHECK(char_search.seen.size() == 6);
        std::cout << "4 linked-only search declarations and 2 single-Char controls\n";
        return;
    }
    if (extended) check_literals(module);
    if (extended) check_exceptions(module);
    const auto& tables = module.tables;
    uint32_t generic = 0, plain = 0, delegate_ctor = 0, delegate_invoke = 0;
    uint32_t constrained = 0, declarations = 0, defaults = 0, structs = 0;
    for (const auto& method : image.methods) {
        if (method.name == "SelectFirst") generic = method.token;
        if (method.name == "Head") plain = method.token;
        if (method.name == "StructValue") constrained = method.token;
        const uint32_t owner = module.owners.at(method.token);
        if (method.name == "DefaultRead") {
            const auto call = bind_call(module, method.token);
            CHECK(call.builtin == Builtin::None && call.owner.token == owner && module.classes.at(owner).is_interface);
            CHECK(call.signature.instance && method.il_size && call.signature.result.kind == Kind::I32);
            ++defaults;
        }
        if (tables.string(tables.get(2, owner & 0xffffff, 1)) == "Pair") {
            const auto call = bind_call(module, method.token);
            CHECK(call.builtin == Builtin::None && call.owner.kind == Kind::Struct && call.owner.token == owner);
            CHECK(call.signature.instance && method.il_size);
            if (method.name == ".ctor") {
                CHECK(call.signature.result.kind == Kind::Void);
                CHECK(call.signature.parameters == std::vector<Type>(2, Type{Kind::I32}));
            } else {
                CHECK(method.name == "Sum" && call.signature.result.kind == Kind::I32 && call.signature.parameters.empty());
            }
            ++structs;
        }
        if (method.name == "Read") {
            const auto call = bind_call(module, method.token);
            CHECK(call.builtin == Builtin::None && call.method == method.token);
            CHECK(call.owner.kind == Kind::Object && call.owner.token == module.owners.at(method.token));
            CHECK(call.signature.instance && call.signature.result.kind == Kind::I32);
            CHECK(call.signature.parameters == std::vector<Type>(1, Type{Kind::I32}));
            const auto at = tables.offset(6, method.token & 0xffffff, 2);
            reject_byte(module, method.token, at, static_cast<uint8_t>(bytes[at] & ~0x40u));
            ++declarations;
        }
        if (module.classes.at(module.owners.at(method.token)).delegate) {
            if (method.name == ".ctor") delegate_ctor = method.token;
            if (method.name == "Invoke") delegate_invoke = method.token;
        }
    }
    CHECK(generic && plain && delegate_ctor && delegate_invoke);
    CHECK(declarations == (extended ? 2u : 0u));
    CHECK(defaults == (extended ? 1u : 0u) && structs == (extended ? 2u : 0u));
    const auto local = bind_call(module, plain);
    CHECK(local.builtin == Builtin::None && local.method == plain && !local.signature.instance);
    CHECK(local.signature.result.kind == Kind::I32 && local.signature.parameters.size() == 1);
    CHECK(local.signature.parameters[0].kind == Kind::ReadOnlySpan);
    const auto ctor = bind_call(module, delegate_ctor);
    const auto invoke = bind_call(module, delegate_invoke);
    CHECK(ctor.builtin == Builtin::DelegateCtor && ctor.signature.instance);
    CHECK(ctor.signature.parameters.size() == 2 && ctor.signature.parameters[1].kind == Kind::Function);
    const auto& ctor_method = image.methods[(delegate_ctor & 0xffffff) - 1];
    reject_byte(module, delegate_ctor, ctor_method.signature_offset + 4, 8); // int32, not a function slot
    CHECK(invoke.builtin == Builtin::DelegateInvoke && invoke.owner == ctor.owner);
    CHECK(invoke.owner.token == module.owners.at(delegate_invoke));
    CHECK(invoke.signature.parameters == std::vector<Type>(4, Type{Kind::ByRef}));
    rejected(module, generic, 5);
    rejected(module, 0x06000000, 3);
    rejected(module, 0x0affffff, 3);
    rejected(module, 0x01000001, 3);
    rejected(module, 0x2bffffff, 3);

    LinqChecks linq;
    GenericExtensions extensions;
    ThrowChecks helpers;
    uint32_t string_factory = 0, nested_factory = 0;
    std::map<Builtin, unsigned> array_methods;
    unsigned create = 0, specialized = 0, constraints = 0, reverse = 0;
    for (uint32_t row = 1; row <= tables.count(43); ++row) {
        const uint32_t token = 0x2b000000 | row;
        const auto target = tables.get(43, row, 0);
        if ((target & 1) && linq.check(module, token, target >> 1)) continue;
        if ((target & 1) && extensions.check(module, token, target >> 1)) continue;
        if ((target & 1) && helpers.check(module, token, target >> 1)) continue;
        const auto local_name = (target & 1) ? std::string_view{} :
            std::string_view(image.methods.at((target >> 1) - 1).name);
        if (local_name == "GenericFactory" || local_name == "GenericNestedFactory") {
            // Exercise the same closed caller identity used by the planner.
            const auto closed = close_method(module, token);
            CHECK(closed.arguments == std::vector<Type>(1, Type{Kind::String}));
            const auto& factory = image.methods.at((closed.method & 0xffffff) - 1);
            CHECK(factory.il_size == 6 && bytes[factory.il_offset] == 0x73);
            const uint32_t ctor_token = metadata::ByteReader(bytes).read32(factory.il_offset + 1);
            const auto bound = bind_call(module, ctor_token, closed.method, false);
            CHECK(bound.builtin == Builtin::ExceptionCtor && bound.owner.kind == Kind::Exception);
            CHECK(bound.owner.token == module.owners.at(ctor_token));
            if (local_name == "GenericFactory") {
                string_factory = closed.method;
                CHECK(bound.owner.token == module.owners.at(closed.method));
            } else {
                nested_factory = closed.method;
                CHECK(bound.owner.token != module.owners.at(closed.method));
            }
            rejected(module, ctor_token, 5, 0, false);
            rejected(module, ctor_token, 5, generic, false);
            continue;
        }
        const auto call = bind_call(module, token);
        if (call.owner.kind != Kind::Array) {
            CHECK(call.signature.result.kind == (call.builtin == Builtin::CreateSpan ? Kind::ReadOnlySpan : Kind::I32));
            CHECK(!call.signature.instance && call.signature.parameters.size() == 1);
        }
        if (call.method == generic) {
            CHECK(call.builtin == Builtin::None && call.signature.parameters[0].kind == Kind::ReadOnlySpan);
            ++specialized;
        } else if (call.method == constrained) {
            CHECK(call.builtin == Builtin::None && call.signature.parameters[0].kind == Kind::I32);
            const uint32_t owner = ((constrained & 0xffffff) << 1) | 1;
            for (uint32_t param = 1; param <= tables.count(42); ++param) {
                if (tables.get(42, param, 2) == owner) {
                    reject_byte(module, token, tables.offset(42, param, 1), 4); // class constraint
                    ++constraints;
                }
            }
        } else if (call.builtin == Builtin::ArrayReverse) {
            check_extended(call);
            rejected(module, call.method, 5); // open Reverse<T> lacks a MethodSpec
            ++reverse;
        } else if (call.owner.kind == Kind::Array) {
            ++array_methods[call.builtin];
            const auto ref = call.method & 0xffffff;
            const auto name = tables.string(tables.get(10, ref, 1));
            const auto sig = tables.blob(tables.get(10, ref, 2));
            rejected(module, call.method, 5);
            const auto& args = call.signature.parameters;
            CHECK(!call.signature.instance && args.size() == bytes[sig.offset + 2]);
            if (name == "Empty") {
                CHECK(call.builtin == Builtin::ArrayEmpty && args.empty() && call.signature.result.kind == Kind::Array);
                reject_byte(module, token, sig.offset + 4, 0x13);
            } else {
                CHECK(args.size() >= 2 && args.size() <= 4 && args[0].kind == Kind::Array);
                for (size_t i = 1; i < args.size(); ++i) CHECK(args[i].kind == Kind::I32);
                if (name == "Fill") {
                    CHECK(call.builtin == Builtin::ArrayFill && call.signature.result.kind == Kind::Void);
                    CHECK(args.size() == 2 || args.size() == 4);
                } else {
                    CHECK(call.builtin == (name == "IndexOf" ? Builtin::ArrayIndexOf : Builtin::ArrayLastIndexOf));
                    CHECK(call.signature.result.kind == Kind::I32);
                }
                reject_byte(module, token, sig.offset + 7, 0x13); // !0 instead of !!0 for value
            }
        } else {
            CHECK(call.builtin == Builtin::CreateSpan && call.signature.parameters[0].kind == Kind::FieldHandle);
            rejected(module, call.method, 5);
            ++create;
        }
        const auto instantiation = tables.blob(tables.get(43, row, 1));
        CHECK(instantiation.size == 3 && bytes[instantiation.offset + 2] == 8);
        reject_byte(module, token, instantiation.offset + 2, 9); // uint is a different closed method
    }
    CHECK(create == 1 && specialized == 1);
    CHECK(constraints == (extended ? 1u : 0u));
    CHECK(reverse == (extended ? 2u : 0u));
    CHECK((string_factory != 0) == extended);
    CHECK((nested_factory != 0) == extended);

    std::map<Builtin, unsigned> hits;
    uint32_t open_indexers = 0, unsupported = 0, attributes = 0, abs_refs = 0;
    uint32_t linked_comparisons = 0, linked_substrings = 0;
    unsigned empty_refs = 0, whitespace_refs = 0;
    for (uint32_t row = 1; row <= tables.count(10); ++row) {
        const auto name = tables.string(tables.get(10, row, 1));
        const uint32_t token = 0x0a000000 | row;
        if (linq.check(module, token, row)) continue;
        if (extensions.check(module, token, row)) continue;
        if (helpers.check(module, token, row)) continue;
        const uint32_t parent = tables.get(10, row, 0);
        const auto sig = tables.blob(tables.get(10, row, 2));
        if (name == ".ctor" && (parent & 7) == 1) {
            const auto type = tables.string(tables.get(1, parent >> 3, 1));
            if (type == "DebuggableAttribute") {
                const auto attr = bind_call(module, token);
                CHECK(attr.method == token && attr.builtin == Builtin::ProcessStart);
                CHECK(attr.owner == diagnostics::attributes::debug_type && attr.signature.instance);
                CHECK(attr.signature.result.kind == Kind::Void);
                CHECK(attr.signature.parameters == std::vector<Type>(1, Type{Kind::I32}));
                reject_byte(module, token, sig.offset + 3, 0x12); // class instead of the nested enum
                reject_index(module, token, tables.offset(10, row, 1), tables.get(1, parent >> 3, 1));
                ++attributes;
                continue;
            }
            if (type == "ExtensionAttribute" || type == "RuntimeCompatibilityAttribute" ||
                type == "CompilationRelaxationsAttribute" || type == "TargetFrameworkAttribute" ||
                type == "AssemblyCompanyAttribute" || type == "AssemblyConfigurationAttribute" ||
                type == "AssemblyFileVersionAttribute" || type == "AssemblyInformationalVersionAttribute" ||
                type == "AssemblyProductAttribute" || type == "AssemblyTitleAttribute" ||
                type == "UnverifiableCodeAttribute" ||
                type == "RefSafetyRulesAttribute" || type == "NullableContextAttribute" ||
                type == "NullableAttribute" || type == "ScopedRefAttribute" ||
                type == "IsReadOnlyAttribute" || type == "RequiresLocationAttribute" ||
                type == "CompilerGeneratedAttribute" || type == "ExtensionMarkerAttribute" ||
                type == "CompilerFeatureRequiredAttribute") {
                const auto attr = bind_call(module, token);
                CHECK(attr.method == token && attr.builtin == Builtin::AttributeCtor);
                CHECK(attr.owner.kind == Kind::Attribute && attr.owner.token == (0x01000000u | (parent >> 3)));
                CHECK(attr.signature.instance && attr.signature.result.kind == Kind::Void);
                const auto& args = attr.signature.parameters;
                CHECK(args.size() == bytes[sig.offset + 1]);
                if (!args.empty()) {
                    const auto tag = bytes[sig.offset + 3];
                    const auto kind = tag == 0x1d ? Kind::ByteArray : tag == 0x0e ? Kind::String : Kind::I32;
                    CHECK(args.size() == 1 && args.front().kind == kind);
                    reject_byte(module, token, sig.offset + sig.size - 1, 9);
                }
                // Roslyn can share this constructor signature with a MethodDef.
                // Mutate only the MemberRef name to preserve the enclosing image.
                reject_index(module, token, tables.offset(10, row, 1), tables.get(1, parent >> 3, 1));
                ++attributes;
                continue;
            }
            if (type != "Action" && type != "Object" && type.find("Exception") == std::string_view::npos) {
                rejected(module, token, 5);
                continue;
            }
        }
        if (name == "CreateSpan" || ((parent & 7) == 1 && bytes[sig.offset] == 0x10 &&
            tables.string(tables.get(1, parent >> 3, 1)) == "Array")) continue;
        if (name == "Abs") {
            check_abs_signature(module, token, 0x0d); // Double
            rejected(module, token, 5);
            ++abs_refs;
            continue;
        }
        if (name == "Invoke" && (parent & 7) == 4) {
            rejected(module, token, 5);
            ++unsupported;
            continue;
        }
        if (name == "get_Length" && (parent & 7) == 4) {
            const auto target = tables.blob(tables.get(27, parent >> 3, 0));
            if (bytes[target.offset + target.size - 1] == 4) {
                rejected(module, token, 5);
                ++unsupported;
                continue;
            }
        }
        if ((parent & 7) == 1 && tables.string(tables.get(1, parent >> 3, 1)) == "String") {
            if (char_search.check(module, row)) continue;
            const std::vector<uint8_t> signature(bytes.data() + sig.offset, bytes.data() + sig.offset + sig.size);
            if (name == "IsNullOrEmpty" || name == "IsNullOrWhiteSpace") {
                CHECK(signature == std::vector<uint8_t>({0, 1, 2, 0x0e}));
                rejected(module, token, 5);
                // The static signature is also shared by MethodDefs. Point only this
                // MemberRef at an existing instance Boolean(String) signature.
                uint32_t instance = 0;
                for (uint32_t i = 1; i <= tables.count(10); ++i) {
                    if (tables.get(10, i, 0) != parent) continue;
                    const auto candidate = tables.blob(tables.get(10, i, 2));
                    const auto begin = bytes.data() + candidate.offset;
                    if (std::vector<uint8_t>(begin, begin + candidate.size) == std::vector<uint8_t>{0x20, 1, 2, 14}) {
                        instance = tables.get(10, i, 2);
                        break;
                    }
                }
                CHECK(instance);
                reject_index(module, token, tables.offset(10, row, 2), instance);
                reject_byte(module, token, sig.offset + 2, 8); // Int32 result
                reject_byte(module, token, sig.offset + 3, 0x1c); // Object argument
                if (name == "IsNullOrEmpty") ++empty_refs;
                else ++whitespace_refs;
                continue;
            }
            const bool compare = name == "CompareOrdinal" && signature == std::vector<uint8_t>{0, 2, 8, 14, 14};
            const bool contains = name == "Contains" && signature == std::vector<uint8_t>{0x20, 1, 2, 14};
            if (compare || contains) {
                // Linked-only declarations must never receive a native slot.
                rejected(module, token, 5);
                reject_byte(module, token, sig.offset + 3, 9);
                if (compare) ++linked_comparisons;
                else ++linked_substrings;
                continue;
            }
        }
        const auto call = bind_call(module, token, generic);
        if (call.builtin == Builtin::StringExtra && name != "Trim") {
            CHECK(name == "IndexOf" || name == "LastIndexOf" || name == "CompareTo" ||
                  name == "StartsWith" || name == "EndsWith" || name == "Compare");
            CHECK(call.owner.kind == Kind::String && call.signature.result.kind == Kind::I32);
            CHECK(call.signature.instance == (name != "Compare"));
            const auto& args = call.signature.parameters;
            CHECK(!args.empty() && args.size() == bytes[sig.offset + 1]);
            for (size_t i = 0; i < args.size(); ++i) {
                const bool text = i == 0 || (name == "Compare" && i == 1);
                CHECK(args[i].kind == (text ? Kind::String : Kind::I32));
                reject_byte(module, token, sig.offset + 3 + i, 9); // UInt32 in place of String, Int32 or Boolean
            }
            reject_index(module, token, tables.offset(10, row, 1), tables.get(1, parent >> 3, 1));
        }
        if (name == "Trim" && bytes[sig.offset + 1] == 1 && bytes[sig.offset + 3] == 0x1d) {
            CHECK(call.builtin == Builtin::StringExtra && call.signature.instance);
            CHECK(call.signature.parameters == std::vector<Type>(1, Type{Kind::CharArray}));
            reject_byte(module, token, sig.offset + 4, 5); // byte[] in place of char[]
        }
        ++hits[call.builtin];
        CHECK(call.method == token);
        check_extended(call);
        if (call.builtin == Builtin::SpanPointerCtor) {
            reject_byte(module, token, sig.offset + 4, 8); // int* instead of void*
        }
        if (call.builtin == Builtin::SpanToReadOnlySpan) {
            CHECK(call.owner.kind == Kind::Span && call.signature.result.kind == Kind::ReadOnlySpan);
            CHECK(!call.signature.instance && call.signature.parameters == std::vector<Type>(1, Type{Kind::Span}));
            reject_byte(module, token, sig.offset + sig.size - 2, 0x1e); // !!0 instead of !0
        }
        if (call.builtin == Builtin::DelegateGetInvocationList || call.builtin == Builtin::DelegateCombineArray) {
            const auto at = sig.offset + sig.size - 1;
            reject_byte(module, token, at, bytes[at] ^ 4); // wrong element TypeRef
        }
        if (call.builtin == Builtin::DelegateClone) reject_byte(module, token, sig.offset + 2, 0x0e);
        if ((name == "PadLeft" || name == "PadRight") && call.signature.parameters.size() == 2) {
            reject_byte(module, token, sig.offset + 4, 8); // second argument must be Char
        }
        if (call.builtin == Builtin::RemoveAll) {
            CHECK(name == "RemoveAll");
            reject_byte(module, token, sig.offset + 2, 0x11); // value type instead of Delegate reference
            // Keep the owner as System.Delegate. The result and both arguments
            // must independently reference that same framework type.
            const size_t stride = (sig.size - 2) / 3;
            CHECK(stride == 2 || stride == 3);
            for (size_t at = 1 + stride; at < sig.size; at += stride) {
                reject_byte(module, token, sig.offset + at, bytes[sig.offset + at] ^ 4); // adjacent TypeRef
            }
        }
        if (call.builtin == Builtin::Calendar) check_calendar(module, row, name, call);
        if (call.builtin == Builtin::ExceptionCtor) {
            CHECK(call.owner.kind == Kind::Exception && call.owner.token == (0x01000000 | (parent >> 3)));
            CHECK(call.signature.instance && call.signature.result.kind == Kind::Void);
            const auto scope = tables.get(1, parent >> 3, 0);
            CHECK((scope & 3) == 2);
            reject_byte(module, token, tables.offset(35, scope >> 2, 0), 9);
            const auto& args = call.signature.parameters;
            CHECK(args.size() == bytes[sig.offset + 1] && args.size() <= 2);
            if (!args.empty()) CHECK(args[0].kind == Kind::String);
            if (args.size() == 2 && sig.size == 5 && bytes[sig.offset + 4] == 0x0e) {
                CHECK(tables.string(tables.get(1, parent >> 3, 1)) == "ArgumentException");
                CHECK(args[1].kind == Kind::String && call.id != 0);
                reject_byte(module, token, sig.offset + 4, 0x1c);
            } else if (args.size() == 2) {
                CHECK(args[1].kind == Kind::Exception && (args[1].token >> 24) == 1);
                CHECK(tables.string(tables.get(1, args[1].token & 0xffffff, 1)) == "Exception");
                const auto last = sig.offset + sig.size - 1;
                reject_byte(module, token, last, bytes[last] ^ 4);
            }
            if (extended && args.empty() && tables.string(tables.get(1, parent >> 3, 1)) == "Exception") {
                uint32_t denied = 0;
                for (uint32_t i = 1; i <= tables.count(1); ++i) {
                    if (tables.string(tables.get(1, i, 1)) == "TypeInitializationException") denied = (i << 3) | 1;
                }
                CHECK(denied);
                reject_index(module, token, tables.offset(10, row, 0), denied);
                // Keep System as the namespace but move Runtime into Name.
                // Joining the two fields with a dot would hide this mismatch.
                uint32_t dotted = 0;
                for (uint32_t i = 1; i <= tables.count(2); ++i) {
                    const auto ns = tables.get(2, i, 2);
                    if (tables.string(ns) == "Runtime.AmbiguousImplementationException") dotted = ns;
                }
                CHECK(dotted);
                reject_index(module, token, tables.offset(1, parent >> 3, 1), dotted);
            }
        }
        if (call.builtin == Builtin::TypedReferenceEquals || call.builtin == Builtin::TypedReferenceHashCode) {
            // The hash blob can be shared with an instance MethodDef. Changing its
            // convention in place would invalidate that declaration before binding.
            if (call.builtin == Builtin::TypedReferenceEquals) reject_byte(module, token, sig.offset, 0);
            reject_byte(module, token, sig.offset + 2, call.builtin == Builtin::TypedReferenceEquals ? 8 : 2);
            if (call.builtin == Builtin::TypedReferenceEquals) reject_byte(module, token, sig.offset + 3, 0x0e);
        }
        if (call.builtin == Builtin::TypedReferenceToObject || call.builtin == Builtin::TypedReferenceSet ||
            call.builtin == Builtin::TypedReferenceGetTargetType || call.builtin == Builtin::TypedReferenceTargetTypeToken) {
            const auto arg = sig.offset + sig.size - call.signature.parameters.size();
            CHECK(bytes[arg] == 0x16);
            reject_byte(module, token, arg, 8); // Int32 cannot replace a typed reference
            if (call.builtin == Builtin::TypedReferenceSet) {
                reject_byte(module, token, arg + 1, 0x0e); // Object parameter changed to String
            }
        }
        if (call.builtin == Builtin::TypeGetTypeFromHandle) {
            const auto last = sig.offset + sig.size - 1;
            reject_byte(module, token, last, bytes[last] ^ 4); // adjacent TypeRef instead of RuntimeTypeHandle
        }
        if (call.builtin == Builtin::ObjectStaticEquals || call.builtin == Builtin::ObjectReferenceEquals) {
            reject_byte(module, token, sig.offset + 3, 0x0e);
            reject_byte(module, token, sig.offset + 4, 0x0e);
        }
        if (call.builtin == Builtin::StringCompare || call.builtin == Builtin::StringIndexOfString ||
            call.builtin == Builtin::StringIndexOfCharOrdinal ||
            call.builtin == Builtin::StringLastIndexOfString || call.builtin == Builtin::StringContainsOrdinal ||
            call.builtin == Builtin::StringContainsCharOrdinal || call.builtin == Builtin::StringEqualsOrdinal) {
            uint32_t comparison = 0, other = 0;
            for (uint32_t i = 1; i <= tables.count(1); ++i) {
                const auto index = tables.get(1, i, 1);
                if (tables.string(index) == "StringComparison") comparison = i;
                if (tables.string(index) == "Int32") other = index;
            }
            CHECK(comparison && other);
            reject_index(module, token, tables.offset(1, comparison, 1), other);
        }
        if (call.builtin == Builtin::StringStartsWith) {
            reject_byte(module, token, sig.offset + 4, 0x12); // enum must be a value type
        }
        if (call.builtin == Builtin::ArrayCopy) {
            reject_byte(module, token, sig.offset + 3, 0x11); // array must be a class
        }
        if (call.builtin == Builtin::ArrayExtension) {
            const auto& args = call.signature.parameters;
            CHECK(!call.signature.instance && !args.empty() && args[0].kind == Kind::Array);
            if (name == "Copy") {
                CHECK(call.signature.result.kind == Kind::Void && args.size() == 3);
                CHECK(args[1].kind == Kind::Array && args[2].kind == Kind::I64);
            } else {
                CHECK(name == "IndexOf" && call.signature.result.kind == Kind::I32);
                CHECK(args.size() == 2 && args[1].kind == Kind::Object);
            }
            reject_byte(module, token, sig.offset + sig.size - 1, 0x0b);
        }
        if (call.builtin == Builtin::SpanSlice || call.builtin == Builtin::SpanIsEmpty ||
            call.builtin == Builtin::SpanArrayCtor) {
            CHECK(call.signature.instance && (call.owner.kind == Kind::ReadOnlySpan || call.owner.kind == Kind::Span));
            const auto& args = call.signature.parameters;
            if (call.builtin == Builtin::SpanSlice) {
                CHECK(call.signature.result == call.owner && (args.size() == 1 || args.size() == 2));
                CHECK(args == std::vector<Type>(args.size(), Type{Kind::I32}));
                if (call.owner.kind == Kind::ReadOnlySpan) {
                    // The return type of Slice cannot upgrade a read-only view.
                    // TypeRef widths may differ, so swap the whole signature.
                    uint32_t writable_signature = 0;
                    for (uint32_t i = 1; i <= tables.count(10); ++i) {
                        if (tables.string(tables.get(10, i, 1)) != "Slice") continue;
                        const auto candidate = bind_call(module, 0x0a000000 | i);
                        if (candidate.owner.kind == Kind::Span && candidate.signature.parameters == args) {
                            writable_signature = tables.get(10, i, 2);
                        }
                    }
                    CHECK(writable_signature);
                    reject_index(module, token, tables.offset(10, row, 2), writable_signature);
                }
            } else if (call.builtin == Builtin::SpanArrayCtor) {
                CHECK(call.signature.result.kind == Kind::Void && (args.size() == 1 || args.size() == 3));
                CHECK(args[0].kind == Kind::Array);
                CHECK(args.size() == 1 || (args[1].kind == Kind::I32 && args[2].kind == Kind::I32));
            } else {
                CHECK(call.signature.result.kind == Kind::I32 && args.empty());
            }
        }
        if (call.builtin == Builtin::SpanItem) {
            const auto target = tables.blob(tables.get(27, parent >> 3, 0));
            if (bytes[target.offset + target.size - 1] == 0) {
                rejected(module, token, 3, plain);
                rejected(module, token, 3, generic, false);
                if (extended) rejected(module, token, 3, string_factory, false);
                ++open_indexers;
            } else if (extended) {
                const auto concrete = bind_call(module, token, string_factory, false);
                CHECK(concrete.builtin == Builtin::SpanItem && concrete.owner == call.owner);
                check_byte_indexer(module, token, target, sig, call.owner.kind == Kind::ReadOnlySpan);
            }
            CHECK(call.signature.instance && call.signature.result.kind == Kind::ByRef);
            if (call.owner.kind == Kind::ReadOnlySpan) {
                reject_byte(module, token, sig.offset + 2, 0x20, generic); // modopt instead of modreq
            }
        }
        if (call.builtin == Builtin::ObjectCtor) {
            const uint32_t scope = tables.get(1, parent >> 3, 0);
            const auto key = tables.blob(tables.get(35, scope >> 2, 5));
            reject_byte(module, token, key.offset, bytes[key.offset] ^ 1);
            reject_byte(module, token, tables.offset(35, scope >> 2, 0), 9);
            // Roslyn interns this blob across MethodDefs. Replace only the
            // MemberRef's index so MethodDef validation remains independent.
            uint32_t wrong = 0;
            for (const auto& method : image.methods) {
                if (method.name == "SpanReadOnly") {
                    wrong = tables.get(6, method.token & 0xffffff, 4);
                }
            }
            CHECK(wrong && wrong <= UINT16_MAX && tables.get(10, row, 2) <= UINT16_MAX);
            reject_index(module, token, tables.offset(10, row, 2), wrong);
        }
        if (call.builtin == Builtin::StringChar) {
            reject_byte(module, token, sig.offset + 2, 8); // char and i32 share a stack slot
        }
        if (call.builtin == Builtin::Integer) {
            CHECK(call.id == static_cast<uint32_t>(bcl::IntegerOp::PopCount));
            reject_byte(module, token, sig.offset + 3, 8); // signed overload not present
        }
    }
    CHECK(attributes == (extended ? 22u : 21u));
    CHECK(open_indexers == 1 && hits[Builtin::SpanItem] == 3);
    for (Builtin expected : {Builtin::ObjectCtor, Builtin::ArrayToSpan, Builtin::ArrayToReadOnlySpan,
                             Builtin::Combine, Builtin::Remove, Builtin::DelegateCtor, Builtin::DelegateInvoke}) {
        CHECK(hits[expected] == 1);
    }
    if (extended) {
        CHECK(extensions.arities.size() == 3);
        CHECK(helpers.signed_checks == 3 && helpers.comparisons == 4 && helpers.equalities == 2);
        CHECK(helpers.references == 1 && helpers.pointers == 1);
        CHECK(helpers.empty == 1 && helpers.whitespace == 1);
        CHECK(extensions.arities.at(Builtin::TupleCreate) == 0x83);
        CHECK(extensions.arities.at(Builtin::SpanOperation) == 3);
        CHECK(extensions.arities.at(Builtin::ArrayExtension) == 3);
        CHECK(linq.hits.size() == 16 && linq.extended.size() == 7 && linq.hits.count(LinqOp::LongSum));
        for (const auto& operation : linq.hits) {
            const auto op = operation.first;
            const bool two = op == LinqOp::Min || op == LinqOp::Max || op == LinqOp::FirstOrDefault ||
                             op == LinqOp::LastOrDefault || op == LinqOp::SingleOrDefault;
            CHECK(operation.second == (two ? 2u : 1u));
        }
        CHECK(unsupported == 2 && hits[Builtin::SpanLength] == 2);
        CHECK(abs_refs == 1 && hits[Builtin::MathScalar] == 0);
        CHECK(hits[Builtin::StringExtra] == 9); // eight comparison/search overloads plus Trim(char[])
        CHECK(hits[Builtin::ArrayExtension] == 2);
        CHECK(array_methods[Builtin::ArrayFill] == 2 && array_methods[Builtin::ArrayEmpty] == 1);
        CHECK(array_methods[Builtin::ArrayIndexOf] == 3 && array_methods[Builtin::ArrayLastIndexOf] == 3);
        CHECK(hits[Builtin::StringEqualsOrdinal] == 2 && hits[Builtin::StringLastIndexOfString] == 3);
        for (Builtin expected : {Builtin::StringContainsCharOrdinal, Builtin::StringContainsOrdinal,
                                 Builtin::StringStartsWithChar, Builtin::StringEndsWithChar}) CHECK(hits[expected] == 1);
        CHECK(hits[Builtin::SpanPointerCtor] == 2 && hits[Builtin::SpanToReadOnlySpan] == 1);
        CHECK(hits[Builtin::DelegateGetInvocationList] == 1 && hits[Builtin::DelegateCombineArray] == 1);
        CHECK(hits[Builtin::DelegateClone] == 1 && hits[Builtin::StringInsert] == 1);
        for (Builtin expected : {Builtin::StringRemove, Builtin::StringPadLeft, Builtin::StringPadRight,
                                 Builtin::StringTrim, Builtin::StringTrimStart, Builtin::StringTrimEnd}) {
            CHECK(hits[expected] == 2);
        }
        CHECK(hits[Builtin::StringLength] == 1 && hits[Builtin::StringChar] == 1);
        CHECK(hits[Builtin::StringEqual] == 1 && hits[Builtin::Integer] == 1);
        CHECK(hits[Builtin::Calendar] == 3);
        CHECK(hits[Builtin::StringNotEqual] == 1 && hits[Builtin::StringConcat] == 3);
        CHECK(hits[Builtin::StringSubstring] == 2);
        CHECK(hits[Builtin::StringEquals] == 1 && hits[Builtin::StringIndexOf] == 1);
        CHECK(hits[Builtin::StringLastIndexOf] == 1 && hits[Builtin::RemoveAll] == 1);
        CHECK(char_search.seen.size() == 6);
        CHECK(hits[Builtin::DelegateEqual] == 1 && hits[Builtin::DelegateNotEqual] == 1);
        CHECK(hits[Builtin::SpanArrayCtor] == 4 && hits[Builtin::SpanSlice] == 4 && hits[Builtin::SpanIsEmpty] == 2);
        CHECK(hits[Builtin::ExceptionCtor] == 32);
        for (Builtin expected : {Builtin::ObjectStaticEquals, Builtin::ObjectReferenceEquals, Builtin::ObjectMemberwiseClone,
                                 Builtin::ExceptionMessage, Builtin::ExceptionHResult, Builtin::ExceptionInner,
                                 Builtin::ExceptionBase, Builtin::TypedReferenceToObject, Builtin::TypedReferenceGetTargetType,
                                 Builtin::TypedReferenceEquals, Builtin::TypedReferenceHashCode,
                                 Builtin::TypedReferenceTargetTypeToken, Builtin::TypedReferenceSet, Builtin::TypeGetTypeFromHandle,
                                 Builtin::StringIndexOfCharOrdinal}) CHECK(hits[expected] == 1);
        CHECK(hits[Builtin::StringCompareOrdinal] == 1 && hits[Builtin::StringCompare] == 2);
        CHECK(linked_comparisons == 1 && linked_substrings == 1);
        CHECK(empty_refs == 1 && whitespace_refs == 1);
        CHECK(hits[Builtin::StringIsNullOrEmpty] == 0 && hits[Builtin::StringIsNullOrWhiteSpace] == 0);
        CHECK(hits[static_cast<Builtin>(0x1f)] == 0);
        CHECK(hits[Builtin::StringIndexOfString] == 3);
        CHECK(hits[Builtin::ArrayCopy] == 2 && hits[Builtin::ArrayClear] == 2);
        CHECK(hits[Builtin::ArrayReverse] == 2);
        for (Builtin expected : {Builtin::StringInstanceEquals, Builtin::StringStartsWith, Builtin::StringEndsWith,
                                 Builtin::StringContainsChar, Builtin::StringReplace,
                                 Builtin::StringReplaceChar, Builtin::StringToString, Builtin::DelegateTarget,
                                 Builtin::DelegateHasSingleTarget, Builtin::ObjectEquals}) {
            CHECK(hits[expected] == 1);
        }
    }
    std::cout << (extended ? "Expanded" : "Original") << " typed bindings and rejections OK\n";
}

void check_type_ref_encoding(metadata::Image sample) {
    // Isolate the small decoder tests from the managed image's real tables.
    // Append detached signature fragments only to this private byte copy.
    const auto start = sample.bytes.size();
    sample.bytes.insert(sample.bytes.end(), {
        0x05, 0x80, 0x81, // TypeRef rows 1 and 32
        1, 4, 6, 7,       // row zero and non-TypeRef tags
        0x80, 5,          // overlong row 1
        0xc0, 0, 0, 5,    // overlong row 1
        0xdf, 0xff, 0xff, 0xfd, // outside this module's table
        0xe0               // reserved prefix
    });
    const Module module(sample);
    CHECK(module.tables.count(1) >= 32);
    Shape valid(module, {start, 3});
    uint32_t token = 0;
    CHECK(valid.type_ref(token) && token == 0x01000001);
    CHECK(valid.type_ref(token) && token == 0x01000020 && valid.end());
    const auto invalid = [&](size_t index, size_t count) {
        Shape shape(module, {start + index, count});
        uint32_t output = UINT32_MAX;
        CHECK(!shape.type_ref(output) && output == UINT32_MAX);
        CHECK(!shape.type_ref(output) && output == UINT32_MAX);
    };
    invalid(0, 0);
    invalid(1, 1);
    for (size_t i = 3; i <= 6; ++i) invalid(i, 1);
    invalid(7, 2);
    for (size_t width = 1; width <= 4; ++width) invalid(9, width);
    invalid(13, 4);
    invalid(17, 1);
}

void check_vararg_sites(const Module& module) {
    const auto& t = module.tables;
    const auto& bytes = module.image.bytes;
    const metadata::ByteReader reader(bytes);
    unsigned sites = 0, declarations = 0;
    for (const auto& method : module.image.methods) {
        if (method.type != "VarargBindings") continue;
        if (method.calling_convention == 5) {
            const auto direct = bind_call(module, method.token, method.token);
            CHECK(direct.method == method.token && direct.builtin == Builtin::None);
            CHECK(direct.id == method.parameter_count && direct.signature.parameters.size() == direct.id);
            if (method.name == "Private") rejected(module, method.token, 5);
            ++declarations;
            continue;
        }
        CHECK(method.il_size >= 6);
        const auto at = method.il_offset + method.il_size - 6;
        CHECK(bytes.at(at) == 0x28 && bytes.at(at + 5) == 0x2a);
        const auto token = reader.read32(at + 1);
        ++sites;
        if (method.name == "Empty" && (token >> 24) == 6) {
            const auto direct = bind_call(module, token, method.token);
            CHECK(direct.method == token && direct.id == 1 && direct.builtin == Builtin::None);
            CHECK(direct.signature.parameters == std::vector<Type>(1, Type{Kind::I32}));
            continue;
        }
        CHECK((token >> 24) == 10);
        const auto row = token & 0xffffffu;
        const auto parent = t.get(10, row, 0);
        CHECK((parent & 7) == 3);
        if (method.name == "Unsigned") {
            rejected(module, token, 5, method.token);
            continue;
        }
        if (method.name == "Local") rejected(module, token, 5); // private without an eligible caller
        const auto call = bind_call(module, token, method.token);
        CHECK(call.builtin == Builtin::None && call.method == (0x06000000u | (parent >> 3)));
        CHECK(call.owner.token == module.owners.at(call.method) && !call.signature.instance);
        CHECK(call.id == (method.name == "Single" ? 0u : 1u));
        const auto count = method.name == "Pair" || method.name == "Local" ? 3u : 1u;
        CHECK(call.signature.result == Type{Kind::I32});
        CHECK(call.signature.parameters == std::vector<Type>(count, Type{Kind::I32}));
        if (method.name != "Pair") continue;
        const auto blob = t.blob(t.get(10, row, 2));
        CHECK(blob.size == 7 && bytes.at(blob.offset + 4) == 0x41);
        reject_byte(module, token, blob.offset + 2, 9); // unsigned result
        reject_byte(module, token, blob.offset + 3, 9); // unsigned fixed argument
        reject_byte(module, token, blob.offset + 4, 8, method.token, 3); // missing sentinel
        reject_byte(module, token, blob.offset + 5, 0x41, method.token, 3); // duplicate sentinel
        reject_index(module, token, t.offset(10, row, 1), t.get(6, method.token & 0xffffffu, 3));
    }
    CHECK(sites == 5 && declarations == 3);
}

// C# emits callvirt Object.ToString. Also check the two explicit overrides
// by changing only the MemberRef parent to the matching imported type.
void check_domain_override(const Module& module, uint32_t token, bool domain) {
    const auto& t = module.tables;
    const auto row = token & 0xffffffu;
    CHECK((token >> 24) == 10 && t.string(t.get(10, row, 1)) == "ToString");
    uint32_t type = 0;
    for (uint32_t i = 1; i <= t.count(1); ++i) {
        if (t.string(t.get(1, i, 1)) == (domain ? "AppDomain" : "AssemblyLoadContext")) type = i;
    }
    CHECK(type && type < 8192);
    const auto parent = (type << 3) | 1u;
    const auto offset = t.offset(10, row, 0);
    auto bytes = module.image.bytes;
    bytes.at(offset) = static_cast<uint8_t>(parent);
    bytes.at(offset + 1) = static_cast<uint8_t>(parent >> 8);
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    const Module changed(image);
    const auto call = bind_call(changed, token);
    CHECK(call.builtin == (domain ? Builtin::AppDomain : Builtin::AssemblyContext));
    CHECK(call.signature.instance && call.signature.parameters.empty() && call.signature.result.kind == Kind::String);
    CHECK(call.owner.token == (0x01000000u | type));
    const auto declaration = t.blob(t.get(10, row, 2));
    reject_byte(changed, token, declaration.offset, 0); // static instead of instance
    reject_byte(changed, token, t.offset(35, t.get(1, type, 0) >> 2, 0), 9);
}

void check_site_cache(const Module& module) {
    const auto& bytes = module.image.bytes;
    const auto& t = module.tables;
    unsigned seen = 0;
    for (const auto& method : module.image.methods) {
        if (method.type != "SiteCache") continue;
        CHECK(method.il_size >= 7);
        const auto at = method.il_offset + method.il_size - 6;
        CHECK(bytes.at(at) == 0x28 && bytes.at(at + 5) == 0x2a);
        const auto token = metadata::ByteReader(bytes).read32(at + 1);
        if (method.name == "RememberUnsigned") {
            rejected(module, token, 5, method.token);
            seen |= 1;
            continue;
        }
        const auto call = bind_call(module, token, method.token);
        CHECK(call.builtin == Builtin::Dynamic && call.signature.instance);
        CHECK(call.signature.result.kind == Kind::Void && (call.method >> 24) == 10);
        const auto row = call.method & 0xffffffu;
        const auto parent = t.get(10, row, 0);
        CHECK((parent & 7u) == 1);
        if (method.name == ".ctor") {
            CHECK(token == call.method && call.signature.parameters.empty());
            CHECK(call.owner.kind == Kind::Object && call.owner.token == (0x01000000u | (parent >> 3)));
            CHECK(call.id == DynamicObjects::local_ctor + dynamic_detail::site_binder.token);
            seen |= 2;
        } else {
            CHECK(method.name == "Remember" && (token >> 24) == 43);
            CHECK(call.owner == dynamic_detail::site_binder && call.id == DynamicObjects::cache_target);
            CHECK(call.signature.parameters.size() == 1 && dynamic_target(call.signature.parameters.front()));
            CHECK(t.get(43, token & 0xffffffu, 0) == ((row << 1) | 1u));
            rejected(module, call.method, 5, method.token); // open generic declaration
            const auto declaration = t.blob(t.get(10, row, 2));
            CHECK(declaration.size == 6);
            reject_byte(module, token, declaration.offset + 4, 0x13, method.token); // !0 instead of !!0
            reject_byte(module, token, declaration.offset + 5, 1, method.token, 3); // !!1 instead of !!0
            seen |= 4;
        }
        const auto scope = t.get(1, parent >> 3, 0);
        CHECK((scope & 3u) == 2);
        reject_byte(module, token, t.offset(35, scope >> 2, 0), 9, method.token);
    }
    CHECK(seen == 7);
}

void check_inline_tasks(const Module& module) {
    // Task.WhenAll(t, t, t) uses two local generic helpers emitted by Roslyn.
    const auto& t = module.tables;
    unsigned element = 0, span = 0;
    for (uint32_t row = 1; row <= t.count(43); ++row) {
        const auto target = t.get(43, row, 0);
        const auto blob = t.blob(t.get(43, row, 1));
        if ((target & 1u) || !Shape(module, blob).take({0x0a, 2, 0x15, 0x11})) continue;
        const auto token = 0x2b000000u | row;
        const auto call = bind_call(module, token);
        const auto& sig = call.signature;
        CHECK(call.builtin == Builtin::TaskSpan && (call.id >> 8) == 3);
        CHECK(!sig.instance && sig.parameters.size() == 2);
        CHECK(sig.parameters[0].kind == Kind::TaskInlineAddress && sig.parameters[1].kind == Kind::I32);
        if (sig.result.kind == Kind::TaskElementAddress) ++element;
        else {
            CHECK(sig.result.kind == Kind::TaskSpan);
            ++span;
        }
        // Neither same-width Task<UInt32> nor a modified helper body is interchangeable.
        reject_byte(module, token, blob.offset + blob.size - 1, 9);
        const auto& helper = module.image.methods.at((target >> 1) - 1);
        reject_byte(module, token, helper.il_offset, 3); // ldarg.1 instead of ldarg.0
    }
    CHECK(element == 1 && span == 1);
}

void check_trace_targets(const Module& module) {
    const auto targets = trace_listener_targets(module, false);
    CHECK(targets.size() == 4);
    CHECK(trace_listener_targets(module, true) == targets);
    const auto& t = module.tables;
    unsigned overrides = 0;
    for (const auto& method : module.image.methods) {
        const auto owner = module.owners.at(method.token);
        if (method.type == "OpenListener" || method.type == "MappedListener" || method.type == "EqualityListener") {
            CHECK(!targets.count(owner));
            continue;
        }
        if (method.type != "StringListener") continue;
        CHECK(targets.count(owner) == 1);
        if (method.name == ".ctor") {
            const auto at = method.il_offset + 1;
            CHECK(method.il_size == 7 && module.image.bytes.at(at) == 0x28);
            const auto base = metadata::ByteReader(module.image.bytes).read32(at + 1);
            const auto call = bind_call(module, base, method.token);
            CHECK(call.builtin == Builtin::TraceListenerCtor && trace_listener_type(module, call.owner.token));
            CHECK(call.signature.instance && call.signature.parameters.empty());
            overrides |= 1;
            continue;
        }
        const auto index = method.name == "WriteLine" ? 0u : method.name == "Write" ? 1u :
                           method.name == "Flush" ? 2u : method.name == "Close" ? 3u : 4u;
        CHECK(index < 4 && targets.at(owner | (index << 30)) == method.token);
        overrides |= 2u << index;
        const auto flags = t.offset(6, method.token & 0xffffffu, 2);
        const auto missing = [&](size_t offset, uint8_t value) {
            auto edited = module.image.bytes;
            CHECK(edited.at(offset) != value);
            edited.at(offset) = value;
            const auto changed = metadata::parse_image(edited.data(), edited.size());
            const Module other(changed);
            CHECK(!trace_listener_targets(other, false).count(owner));
            CHECK(!trace_listener_targets(other, true).count(owner));
        };
        missing(flags + 1, module.image.bytes.at(flags + 1) | 1u); // newslot
        missing(flags, static_cast<uint8_t>(method.flags & ~0x40u)); // not virtual
        if (index < 2) missing(method.signature_offset + 3, 0x1c); // Object instead of String
    }
    CHECK(overrides == 31);
}

void verify_extensions(const char* path) {
    std::ifstream file(path, std::ios::binary);
    CHECK(file.good());
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    check_type_ref_encoding(image);
    const Module module(image);
    check_vararg_sites(module);
    check_site_cache(module);
    check_trace_targets(module);
    check_inline_tasks(module);
    const auto& t = module.tables;
    std::map<std::string_view, Builtin> cases{
        {"Listeners", Builtin::TraceDispatch}, {"RegisterListener", Builtin::TraceDispatch},
        {"ClearListeners", Builtin::TraceDispatch}, {"WriteDiagnostic", Builtin::TraceDispatch},
        {"WriteDiagnosticObject", Builtin::TraceDispatch}, {"Trigger", Builtin::TraceDispatch},
        {"Continue", Builtin::TaskValue}, {"ContinueUnsigned", Builtin::None},
        {"InvokeContinuation", Builtin::DelegateInvoke}, {"InvokeWrongContinuation", Builtin::None},
        {"InvokeWrongResult", Builtin::None}, {"AllSpan", Builtin::TaskValue},
        {"TaskCount", Builtin::TaskSpan}, {"WrongTaskCount", Builtin::None},
        {"Map", Builtin::IntList}, {"MapUnsigned", Builtin::None},
        {"Date", Builtin::DateValue}, {"DateTicks", Builtin::DateValue}, {"ParseExactInterval", Builtin::TimeValue},
        {"ResultTask", Builtin::TaskValue}, {"FaultTask", Builtin::TaskValue}, {"Race", Builtin::TaskValue},
        {"All", Builtin::TaskValue},
        {"UnsignedTask", Builtin::None}, {"UnsignedResult", Builtin::None}, {"Result", Builtin::TaskValue},
        {"Await", Builtin::TaskValue}, {"Immediate", Builtin::TaskValueCtor},
        {"Add", Builtin::IntList}, {"AddUnsigned", Builtin::None}, {"ParseNumber", Builtin::ConvertValue},
        {"Address", Builtin::UriCtor}, {"Port", Builtin::Uri}, {"Interval", Builtin::None},
        {"ParseInterval", Builtin::TimeValue}, {"ThreadId", Builtin::AppDomain},
        {"ObjectReferences", Builtin::RuntimeHelper}, {"IntegerReferences", Builtin::RuntimeHelper},
        {"NestedReferences", Builtin::RuntimeHelper}, {"EnumReferences", Builtin::RuntimeHelper},
        {"ClassReferences", Builtin::RuntimeHelper}, {"ArrayReferences", Builtin::RuntimeHelper},
        {"PairReferences", Builtin::RuntimeHelper}, {"UnknownReferences", Builtin::None},
        {"SliceBytes", Builtin::RuntimeHelper}, {"SliceUnits", Builtin::RuntimeHelper},
        {"SliceFlags", Builtin::RuntimeHelper}, {"SimpleName", Builtin::ExceptionExtra},
        {"FullName", Builtin::TypeProperty}, {"ScopeName", Builtin::TypeProperty},
        {"EnumType", Builtin::TypeProperty}, {"ValueTypeFlag", Builtin::TypeProperty},
        {"ByteMemory", Builtin::MemoryView}, {"ByteSegment", Builtin::Segment}, {"ReadGuid", Builtin::GuidValue},
        {"NumberReferences", Builtin::RuntimeHelper}, {"Identity", Builtin::Dynamic},
        {"UnsignedIdentity", Builtin::None},
        {"FieldConstant", Builtin::FieldRawConstant}, {"ProcessorTime", Builtin::TimeValue},
        {"LiteralFlag", Builtin::FieldDetails}, {"StaticFlag", Builtin::FieldDetails},
        {"InitOnlyFlag", Builtin::FieldDetails}, {"FieldFlags", Builtin::FieldDetails},
        {"FieldValue", Builtin::FieldDetails}, {"ByteWindow", Builtin::SpanOperation},
        {"ByteSearch", Builtin::SpanOperation},
        {"AbsLong", Builtin::None}, {"RootFloat", Builtin::MathScalar},
        {"Compatibility", Builtin::TimeValue}, {"Switch", Builtin::TimeValue},
        {"DomainText", Builtin::StringToString}, {"ContextText", Builtin::StringToString},
        {"Resolver", Builtin::AssemblyContextCtor}, {"Custom", Builtin::Composite},
        {"CreateSite", Builtin::Dynamic}, {"UpdateSite", Builtin::Dynamic}, {"UnsignedSite", Builtin::None},
        {"BindSite", Builtin::Dynamic}, {"BindUnsignedSite", Builtin::None},
        {"ManagerSpan", Builtin::MemoryManager}, {"UnsignedManager", Builtin::None},
        {"OwnerMemory", Builtin::MemoryManager}, {"Pin", Builtin::MemoryManager}, {"Unpin", Builtin::MemoryManager},
        {"Observe", Builtin::Observer}, {"ObserveText", Builtin::None}, {"Completed", Builtin::Observer},
        {"Error", Builtin::Observer}, {"Subscribe", Builtin::Observer}, {"DecimalNumber", Builtin::Decimal},
        {"Box", Builtin::StrongBoxCtor}, {"UnsignedBox", Builtin::None}, {"BoxValue", Builtin::StrongBox},
        {"CastText", Builtin::ReferenceSpan}, {"CastTypes", Builtin::None}, {"NextType", Builtin::VarArgs},
        {"CreateNumber", Builtin::StringCreateSpan}, {"CreateText", Builtin::StringCreateSpan},
        {"CreateObject", Builtin::StringCreateSpan}, {"CreateLocal", Builtin::StringCreateSpan},
        {"CreateUnsigned", Builtin::None},
        {"LateIndex", Builtin::LateBinding}, {"Remaining", Builtin::VarArgs}, {"EndArgs", Builtin::VarArgs},
        {"Loaded", Builtin::AssemblyContext}, {"Contexts", Builtin::AssemblyContext},
        {"UnsupportedTypes", Builtin::None},
        {"CollectAll", Builtin::GCCollect}, {"WaitAll", Builtin::GCWaitForPendingFinalizers},
        {"Suppress", Builtin::GCSuppressFinalize}, {"Register", Builtin::GCReRegisterForFinalize},
        {"Root", Builtin::GCKeepAlive}, {"Generation", Builtin::GCCollect},
        {"HighestGeneration", Builtin::GCMaxGeneration}, {"ObjectGeneration", Builtin::GCGetGeneration},
        {"GenerationCount", Builtin::GCCollectionCount}, {"WeakGeneration", Builtin::RootOperation},
        {"FindField", Builtin::TypeGetField}, {"FindPrivate", Builtin::ImageQuery},
        {"MakeReference", Builtin::MakeTypedReference},
        {"Domain", Builtin::AppDomain}, {"DomainId", Builtin::AppDomain}, {"BasePath", Builtin::AppDomain},
        {"AppendInt", Builtin::Builder}, {"AppendDecimal", Builtin::Builder},
        {"AppendNumbers", Builtin::Builder}, {"AppendDecimals", Builtin::None},
        {"StringOrder", Builtin::StringComparer}, {"CultureOrder", Builtin::StringComparer},
        {"GetChars", Builtin::TextEnumerator}, {"TupleLength", Builtin::TupleObject},
        {"ArgumentInfo", Builtin::Dynamic},
        {"Scalar", Builtin::None}, {"Upper", Builtin::Rune},
        {"Window", Builtin::Segment}, {"Count", Builtin::Segment}, {"LongCount", Builtin::None},
        {"Length", Builtin::Binary}, {"Read", Builtin::Binary},
        {"Write", Builtin::Binary}, {"Reverse", Builtin::Binary},
        {"IntegerBytes", Builtin::BitConverter}, {"BytesInteger", Builtin::BitConverter},
        {"BufferByte", Builtin::Buffer}, {"ReadOnly", Builtin::ArrayView}, {"ReadOnlyLong", Builtin::None},
        {"SortNull", Builtin::SpanOperation}, {"SortClass", Builtin::None},
        {"SortBoth", Builtin::SpanOperation}, {"BinarySearch", Builtin::SpanOperation},
        {"Pair", Builtin::ValueTuple}, {"Unsigned", Builtin::None},
        {"LongTuple", Builtin::ValueTuple}, {"LongestTuple", Builtin::ValueTuple},
        {"InvokeOne", Builtin::DelegateInvoke}, {"InvokeDynamic", Builtin::DynamicInvoke},
        {"Enumerate", Builtin::DelegateEnumerate}, {"EnumerateAction", Builtin::None},
        {"Exists", Builtin::ArrayCallback}, {"Convert", Builtin::ArrayCallback},
        {"ConvertLong", Builtin::None}, {"Resize", Builtin::ArrayCallback},
        {"Buffer", Builtin::MemoryView}, {"LongBuffer", Builtin::None},
        {"AsMemory", Builtin::MemoryView}, {"View", Builtin::MemoryView},
        {"CharsAsMemory", Builtin::MemoryView}, {"WordsAsMemory", Builtin::None},
        {"Present", Builtin::Nullable}, {"Compare", Builtin::Nullable}, {"CompareUnsigned", Builtin::None},
        {"ChoiceName", Builtin::EnumOperation}, {"ByteName", Builtin::None},
        {"Loader", Builtin::AssemblyContext}, {"NewLoader", Builtin::AssemblyContextCtor},
        {"Text", Builtin::StringExtraCtor}, {"Characters", Builtin::CharSpan},
        {"JoinStrings", Builtin::Uri}, {"ConcatStrings", Builtin::Uri},
        {"ConcatIntegers", Builtin::None},
        {"CharacterRange", Builtin::CharSpan}, {"CastBytes", Builtin::Binary},
        {"CastShorts", Builtin::None}, {"CastInts", Builtin::None},
        {"FormatChar", Builtin::Interpolated}, {"FormatUnsigned", Builtin::Interpolated},
        {"FormatString", Builtin::Interpolated}, {"FormatDecimal", Builtin::None}
    };
    const auto check = [&](uint32_t token, Builtin expected, uint32_t other_name) {
        if (expected == Builtin::None) {
            rejected(module, token, 5);
            return;
        }
        const auto call = bind_call(module, token);
        if (call.builtin != expected) {
            std::cerr << "unexpected binding for MemberRef " << std::hex << call.method << std::dec
                      << " expected " << static_cast<int>(expected) << " got " << static_cast<int>(call.builtin) << '\n';
        }
        CHECK(call.builtin == expected && (call.method >> 24) == 10);
        const auto row = call.method & 0xffffff;
        if (call.method != token) {
            CHECK((token >> 24) == 43 && t.get(43, token & 0xffffff, 0) == ((row << 1) | 1));
            rejected(module, call.method, 5);
        }
        // Keep the declaration blob. A wrapper may have the same name as
        // its target, so substitute the wrapper class name instead.
        CHECK(t.get(10, row, 1) != other_name);
        reject_index(module, token, t.offset(10, row, 1), other_name);
        const auto parent = t.get(10, row, 0);
        if ((parent & 7) == 1) {
            const auto scope = t.get(1, parent >> 3, 0);
            CHECK((scope & 3) == 2);
            reject_byte(module, token, t.offset(35, scope >> 2, 0), 9);
        }
        const auto& sig = call.signature;
        switch (expected) {
        case Builtin::TraceDispatch: {
            const auto name = t.string(t.get(10, row, 1));
            if (name == "Add" || name == "Clear") {
                CHECK(sig.instance && call.owner.kind == Kind::TraceListeners);
                if (name == "Clear") CHECK(sig.parameters.empty() && sig.result.kind == Kind::Void);
                else {
                    CHECK(sig.parameters.size() == 1 && sig.result.kind == Kind::I32);
                    CHECK(trace_listener_type(module, sig.parameters.front().token));
                }
            } else {
                CHECK(!sig.instance);
                if (name == "get_Listeners") CHECK(sig.parameters.empty() && sig.result.kind == Kind::TraceListeners);
                else if (name == "WriteLine") {
                    const auto declaration = t.blob(t.get(10, row, 2));
                    const auto type = bytes.at(declaration.offset + 3) == 0x1c ? Kind::Object : Kind::String;
                    CHECK(sig.result.kind == Kind::Void && sig.parameters == std::vector<Type>(1, Type{type}));
                    reject_byte(module, token, declaration.offset + 3, 8);
                } else {
                    CHECK(name == "TriggerFailure" && sig.parameters.size() == 5 && sig.result.kind == Kind::Void);
                    CHECK(sig.parameters.front().kind == Kind::I32 && sig.parameters.back().kind == Kind::Exception);
                    const auto declaration = t.blob(t.get(10, row, 2));
                    reject_byte(module, token, declaration.offset + 3, 0x12); // enum marker must be valuetype
                }
            }
            break;
        }
        case Builtin::DateValue: {
            const bool ctor = t.string(t.get(10, row, 1)) == ".ctor";
            CHECK(sig.instance && call.owner.kind == Kind::DateTime);
            CHECK(sig.result.kind == (ctor ? Kind::Void : Kind::I64));
            CHECK(sig.parameters == std::vector<Type>(ctor ? 1 : 0, Type{Kind::I64}));
            const auto declaration = t.blob(t.get(10, row, 2));
            reject_byte(module, token, declaration.offset + declaration.size - 1, 0x0b);
            break;
        }
        case Builtin::DelegateInvoke:
            if (sig.result.kind == Kind::I32) {
                CHECK(sig.instance && task_continuation_delegate(module, call.owner.token));
                CHECK(sig.parameters == std::vector<Type>(1, Type{Kind::TaskValue, 1}));
            }
            break;
        case Builtin::TaskSpan:
            CHECK(sig.instance && call.owner.kind == Kind::TaskSpan && sig.result.kind == Kind::I32);
            CHECK(sig.parameters.empty());
            break;
        case Builtin::TaskValue: {
            const auto name = t.string(t.get(10, row, 1));
            if ((token >> 24) == 43) {
                CHECK(sig.instance == (name == "ContinueWith") && sig.result.kind == Kind::TaskValue);
                if (name == "ContinueWith") {
                    CHECK(sig.parameters.size() == 2 && sig.parameters[1].kind == Kind::I32);
                    CHECK(task_continuation_delegate(module, sig.parameters.front().token));
                } else if (name == "WhenAll") {
                    CHECK(sig.parameters.size() == 1);
                    Shape decl(module, t.blob(t.get(10, row, 2)));
                    CHECK(decl.take({0x10, 1, 1, 0x15, 0x12}) &&
                          decl.runtime("Task`1", "System.Threading.Tasks") && decl.take({1, 0x1d, 0x1e, 0}));
                    const bool span = decl.take({0x15, 0x11});
                    CHECK(sig.parameters.front().kind == (span ? Kind::TaskSpan : Kind::TaskArray));
                } else if (name == "WhenAny") {
                    CHECK(sig.parameters.size() == 2 && sig.parameters.front().kind == Kind::TaskValue);
                    CHECK(sig.parameters.front() == sig.parameters.back());
                } else {
                    CHECK(sig.parameters.size() == 1);
                    CHECK(sig.parameters.front().kind == (name == "FromException" ? Kind::Exception : Kind::I32));
                }
                const auto spec = t.blob(t.get(43, token & 0xffffff, 1));
                reject_byte(module, token, spec.offset + 2, 9);
            } else {
                CHECK(sig.instance && call.owner.kind == Kind::TaskValue && sig.parameters.empty());
                CHECK(sig.result.kind == (name == "GetAwaiter" ? Kind::TaskAwaiter : Kind::I32));
            }
            break;
        }
        case Builtin::TaskValueCtor:
            CHECK(sig.instance && call.owner.kind == Kind::ValueTaskInt && sig.result.kind == Kind::Void);
            CHECK(sig.parameters == std::vector<Type>(1, Type{Kind::I32}));
            break;
        case Builtin::IntList: {
            CHECK(sig.instance && call.owner.kind == Kind::IntList);
            if ((token >> 24) == 43) {
                CHECK(sig.result.kind == Kind::IntList && sig.parameters.size() == 1);
                break;
            }
            CHECK(sig.result.kind == Kind::Void);
            CHECK(sig.parameters == std::vector<Type>(1, Type{Kind::I32}));
            const auto declaration = t.blob(t.get(10, row, 2));
            reject_byte(module, token, declaration.offset + 3, 8); // declaration needs !0
            break;
        }
        case Builtin::ConvertValue:
            CHECK(!sig.instance && sig.result.kind == Kind::I32);
            CHECK(sig.parameters == std::vector<Type>(1, Type{Kind::String}));
            break;
        case Builtin::UriCtor:
            CHECK(sig.instance && call.owner.kind == Kind::Uri && sig.result.kind == Kind::Void);
            CHECK(sig.parameters == std::vector<Type>(1, Type{Kind::String}));
            break;
        case Builtin::Uri:
            if (call.owner.kind == Kind::String) {
                const auto name = t.string(t.get(10, row, 1));
                CHECK((name == "Join" || name == "Concat") && (token >> 24) == 43);
                CHECK(!sig.instance && sig.result.kind == Kind::String);
                CHECK(sig.parameters.size() == (name == "Join" ? 2u : 1u));
                if (name == "Join") CHECK(sig.parameters.front().kind == Kind::I32);
                const Type sequence{Kind::IoRecord, network_option::header_values};
                CHECK(sig.parameters.back() == sequence);
                const auto spec = t.blob(t.get(43, token & 0xffffff, 1));
                reject_byte(module, token, spec.offset + 2, 8); // Int32 instead of String
                break;
            }
            CHECK(sig.instance && call.owner.kind == Kind::Uri && sig.result.kind == Kind::I32);
            CHECK(sig.parameters.empty());
            break;
        case Builtin::ExceptionExtra:
            CHECK(call.id == static_cast<uint32_t>(ExceptionOp::MethodName) && sig.instance);
            CHECK(call.owner.kind == Kind::ExceptionMethod && sig.result.kind == Kind::String && sig.parameters.empty());
            break;
        case Builtin::TypeProperty: {
            const auto declaration = t.blob(t.get(10, row, 2));
            CHECK(sig.instance && call.owner.kind == Kind::RuntimeType && sig.parameters.empty());
            CHECK(call.id >= 1 && call.id <= 5 && sig.result.kind == (call.id < 4 ? Kind::String : Kind::I32));
            reject_byte(module, token, declaration.offset + 2, 8);
            break;
        }
        case Builtin::RuntimeHelper:
            if (call.id == static_cast<uint32_t>(RuntimeHelperOp::SubArray)) {
                CHECK(!sig.instance && sig.parameters.size() == 2 && sig.parameters[0] == sig.result);
                CHECK(sig.parameters[1].kind == Kind::RangeValue);
                const auto spec = t.blob(t.get(43, token & 0xffffffu, 1));
                reject_byte(module, token, spec.offset + 2, 4);
                break;
            }
            CHECK(!sig.instance && sig.result.kind == Kind::I32 && sig.parameters.empty());
            break;
        case Builtin::AppDomain:
            if (t.string(t.get(10, row, 1)) == "get_CurrentManagedThreadId") {
                CHECK(!sig.instance && sig.result.kind == Kind::I32 && sig.parameters.empty());
                // The static ThreadId wrapper shares this signature blob.
                // Redirect only the MemberRef to an instance Int32 getter.
                uint32_t getter = 0;
                for (uint32_t i = 1; i <= t.count(10); ++i) {
                    if (t.string(t.get(10, i, 1)) == "get_Id") getter = t.get(10, i, 2);
                }
                CHECK(getter && Shape(module, t.blob(getter)).end({0x20, 0, 8}));
                reject_index(module, token, t.offset(10, row, 2), getter);
            }
            break;
        case Builtin::FieldRawConstant:
            CHECK(sig.instance && call.owner.kind == Kind::FieldInfo);
            CHECK(sig.result.kind == Kind::Object && sig.parameters.empty());
            break;
        case Builtin::MathScalar: {
            const auto decl = t.blob(t.get(10, row, 2));
            CHECK(!sig.instance && sig.parameters.size() == 1 && sig.result == sig.parameters[0]);
            CHECK(t.string(t.get(10, row, 1)) == "Sqrt" && sig.result.kind == Kind::F32);
            reject_byte(module, token, decl.offset + 3, 5); // a Byte argument cannot reuse this declaration
            break;
        }
        case Builtin::FieldDetails: {
            const std::map<std::string_view, FieldDetail> options{
                {"get_IsLiteral", FieldDetail::IsLiteral}, {"get_IsStatic", FieldDetail::IsStatic},
                {"get_IsInitOnly", FieldDetail::IsInitOnly}, {"get_Attributes", FieldDetail::Attributes},
                {"GetValue", FieldDetail::GetValue}
            };
            const auto op = options.at(t.string(t.get(10, row, 1)));
            CHECK(call.id == static_cast<uint32_t>(op) && sig.instance && call.owner.kind == Kind::FieldInfo);
            const auto decl = t.blob(t.get(10, row, 2));
            if (op == FieldDetail::GetValue) {
                CHECK(sig.result.kind == Kind::Object && sig.parameters == std::vector<Type>(1, Type{Kind::Object}));
                reject_byte(module, token, decl.offset + 3, 0x0e); // String instead of Object
            } else {
                CHECK(sig.result.kind == Kind::I32 && sig.parameters.empty());
                // FieldAttributes is a value type. The flags return Boolean, not Int32.
                reject_byte(module, token, decl.offset + 2, op == FieldDetail::Attributes ? 0x12 : 8);
            }
            break;
        }
        case Builtin::TimeValue: {
            const auto name = t.string(t.get(10, row, 1));
            const auto declaration = t.blob(t.get(10, row, 2));
            if (name == "ParseExact") {
                CHECK(!sig.instance && sig.result.kind == Kind::TimeSpan && sig.parameters.size() == 4);
                CHECK(sig.parameters.back().kind == Kind::I32); // optional TimeSpanStyles
                CHECK(sig.parameters[0].kind == Kind::ReadOnlyCharSpan && sig.parameters[1].kind == Kind::ReadOnlyCharSpan);
                reject_byte(module, token, declaration.offset, 0x20);
            } else if (name == "Parse") {
                CHECK(!sig.instance && sig.result.kind == Kind::TimeSpan);
                CHECK(sig.parameters == std::vector<Type>(1, Type{Kind::String}));
            } else if (name == "SetSwitch") {
                CHECK(!sig.instance && sig.result.kind == Kind::Void && sig.parameters.size() == 2);
                CHECK(sig.parameters.front().kind == Kind::String && sig.parameters.back().kind == Kind::I32);
                reject_byte(module, token, declaration.offset + declaration.size - 1, 8);
            } else {
                CHECK(sig.instance && call.owner.kind == Kind::AppDomain);
                if (name == "IsCompatibilitySwitchSet") {
                    CHECK(sig.result.kind == Kind::NullableBool);
                    CHECK(sig.parameters == std::vector<Type>(1, Type{Kind::String}));
                    reject_byte(module, token, declaration.offset + declaration.size - 2, 8);
                } else CHECK(sig.result.kind == Kind::TimeSpan && sig.parameters.empty());
            }
            break;
        }
        case Builtin::MemoryManager: {
            CHECK(sig.instance);
            const auto name = t.string(t.get(10, row, 1));
            if (name == "GetSpan") CHECK(call.owner == manager_type && sig.result.kind == Kind::Span);
            if (name == "get_Memory") CHECK(call.owner == memory_owner_type && sig.result.kind == Kind::Memory);
            if (name == "Unpin") CHECK(call.owner == pinnable_type && sig.result.kind == Kind::Void);
            if (name == "Pin") {
                CHECK(call.owner == pinnable_type && sig.result.kind == Kind::MemoryHandle);
                CHECK(sig.parameters == std::vector<Type>(1, Type{Kind::I32}));
                const auto declaration = t.blob(t.get(10, row, 2));
                reject_byte(module, token, declaration.offset + declaration.size - 1, 9);
            } else CHECK(sig.parameters.empty());
            break;
        }
        case Builtin::Observer: {
            CHECK(sig.instance);
            const auto name = t.string(t.get(10, row, 1));
            if (name == "Subscribe") {
                CHECK(call.owner == observable_int && sig.result == subscription);
                CHECK(sig.parameters == std::vector<Type>(1, observer_int));
            } else {
                CHECK(call.owner == observer_int && sig.result.kind == Kind::Void);
                if (name == "OnCompleted") CHECK(sig.parameters.empty());
                else {
                    CHECK(sig.parameters.size() == 1);
                    CHECK(sig.parameters.front().kind == (name == "OnError" ? Kind::Exception : Kind::I32));
                }
            }
            break;
        }
        case Builtin::Composite:
            CHECK(sig.instance && sig.result.kind == Kind::String && sig.parameters.size() == 3);
            CHECK(sig.parameters[0].kind == Kind::String && sig.parameters[1].kind == Kind::Object);
            CHECK(sig.parameters[2].kind == Kind::InvariantCulture);
            break;
        case Builtin::Decimal: {
            CHECK(sig.instance && sig.result.kind == Kind::Void && call.owner.kind == Kind::Decimal);
            CHECK(sig.parameters == std::vector<Type>(1, Type{Kind::I32}));
            const auto declaration = t.blob(t.get(10, row, 2));
            reject_byte(module, token, declaration.offset + 3, 5); // Byte instead of Int32
            break;
        }
        case Builtin::LateBinding: {
            CHECK(!sig.instance && sig.result.kind == Kind::Object && sig.parameters.size() == 3);
            CHECK(sig.parameters[0].kind == Kind::Object && sig.parameters[1].kind == Kind::ObjectArray);
            CHECK(sig.parameters[2].kind == Kind::StringArray);
            const auto declaration = t.blob(t.get(10, row, 2));
            reject_byte(module, token, declaration.offset + declaration.size - 1, 0x1c); // object[] for names
            break;
        }
        case Builtin::StrongBoxCtor:
            CHECK(sig.instance && sig.result.kind == Kind::Void && call.owner.kind == Kind::StrongBox);
            CHECK(sig.parameters == std::vector<Type>(1, Type{Kind::I32}));
            break;
        case Builtin::StrongBox:
            CHECK(sig.instance && sig.result.kind == Kind::Object && call.owner.kind == Kind::StrongBox);
            CHECK(sig.parameters.empty());
            break;
        case Builtin::ReferenceSpan:
            CHECK(!sig.instance && sig.result.kind == Kind::ReadOnlyObjectSpan);
            CHECK(sig.parameters == std::vector<Type>(1, Type{Kind::ReadOnlyStringSpan}));
            break;
        case Builtin::StringCreateSpan: {
            CHECK(!sig.instance && sig.result.kind == Kind::String && sig.parameters.size() == 3);
            CHECK(sig.parameters.front().kind == Kind::I32 && sig.parameters.back().kind == Kind::Null);
            const auto spec = t.blob(t.get(43, token & 0xffffff, 1));
            const auto tag = bytes.at(spec.offset + 2);
            const auto state = sig.parameters[1];
            CHECK(state.kind == (tag == 8 ? Kind::I32 : tag == 0x0e ? Kind::String : Kind::Object));
            CHECK(tag == 0x12 ? (state.token >> 24) == 2 : !state.token);
            break;
        }
        case Builtin::VarArgs: {
            CHECK(sig.instance && call.owner.kind == Kind::ArgIterator && sig.parameters.empty());
            const auto name = t.string(t.get(10, row, 1));
            CHECK(sig.result.kind == (name == "End" ? Kind::Void :
                                      name == "GetNextArgType" ? Kind::TypeHandle : Kind::I32));
            break;
        }
        case Builtin::AssemblyContext:
            if ((token >> 24) == 43) {
                CHECK(!sig.instance && sig.result.kind == Kind::AssemblyArray && sig.parameters.size() == 1);
                CHECK(sig.parameters.front().kind == Kind::AssemblyEnumerable);
                CHECK((sig.result.token >> 24) == 1 && sig.parameters.front().token == sig.result.token);
            }
            break;
        case Builtin::Rune:
        case Builtin::StringComparer:
            if (t.string(t.get(10, row, 1)) == "ToUpper" || t.string(t.get(10, row, 1)) == "Create") {
                CHECK(!sig.instance && sig.parameters.size() == 2);
                const bool rune = expected == Builtin::Rune;
                CHECK(sig.result.kind == (rune ? Kind::Rune : Kind::StringComparer));
                CHECK(sig.parameters[rune ? 1 : 0].kind == Kind::InvariantCulture);
                CHECK(sig.parameters[rune ? 0 : 1].kind == (rune ? Kind::Rune : Kind::I32));
                const auto declaration = t.blob(t.get(10, row, 2));
                const auto at = declaration.offset + declaration.size - (rune ? 1 : 2);
                reject_byte(module, token, at, bytes.at(at) ^ 4); // a different TypeRef
            }
            break;
        case Builtin::ObjectFinalize:
            CHECK(sig.instance && sig.result.kind == Kind::Void && sig.parameters.empty());
            CHECK(call.owner == Type{Kind::Object});
            break;
        case Builtin::GCCollect:
            CHECK(!sig.instance && sig.result.kind == Kind::Void);
            CHECK(sig.parameters.size() == t.blob(t.get(10, row, 2)).size - 3);
            if (!sig.parameters.empty()) CHECK(sig.parameters == std::vector<Type>(1, Type{Kind::I32}));
            break;
        case Builtin::GCMaxGeneration:
            CHECK(!sig.instance && sig.result.kind == Kind::I32 && sig.parameters.empty());
            break;
        case Builtin::GCGetGeneration: case Builtin::GCCollectionCount:
            CHECK(!sig.instance && sig.result.kind == Kind::I32);
            CHECK(sig.parameters == std::vector<Type>(1, Type{expected == Builtin::GCGetGeneration ?
                                                              Kind::Object : Kind::I32}));
            break;
        case Builtin::RootOperation:
            CHECK(call.id == static_cast<uint32_t>(root_bind::Op::Generation));
            CHECK(!sig.instance && sig.result.kind == Kind::I32);
            CHECK(sig.parameters == std::vector<Type>(1, root_bind::untyped));
            reject_byte(module, token, t.blob(t.get(10, row, 2)).offset + 3, 0x11);
            break;
        case Builtin::GCWaitForPendingFinalizers:
            CHECK(!sig.instance && sig.result.kind == Kind::Void && sig.parameters.empty());
            break;
        case Builtin::GCSuppressFinalize: case Builtin::GCReRegisterForFinalize: case Builtin::GCKeepAlive:
            CHECK(!sig.instance && sig.result.kind == Kind::Void);
            CHECK(sig.parameters == std::vector<Type>(1, Type{Kind::Object}));
            break;
        case Builtin::TypeGetField:
            CHECK(sig.instance && call.owner.kind == Kind::RuntimeType && sig.result.kind == Kind::FieldInfo);
            CHECK(sig.parameters == std::vector<Type>(1, Type{Kind::String}));
            break;
        case Builtin::ImageQuery: {
            CHECK(call.id == static_cast<uint32_t>(member_query::Op::One));
            CHECK(sig.instance && call.owner.kind == Kind::RuntimeType && sig.result.kind == Kind::FieldInfo);
            CHECK(sig.parameters == std::vector<Type>({{Kind::String}, {Kind::I32}}));
            const auto decl = t.blob(t.get(10, row, 2));
            Shape shape(module, decl);
            CHECK(shape.take({0x20, 2, 0x12}) && shape.runtime("FieldInfo", "System.Reflection"));
            CHECK(shape.take({0x0e}));
            reject_byte(module, token, decl.offset + decl.size - shape.remaining(), 0x12);
            break;
        }
        case Builtin::MakeTypedReference:
            CHECK(!sig.instance && sig.result.kind == Kind::TypedRef && sig.parameters.size() == 2);
            CHECK(sig.parameters[0].kind == Kind::Object && sig.parameters[1].kind == Kind::FieldInfoArray);
            break;
        case Builtin::EnumOperation:
            CHECK(!sig.instance && sig.result.kind == Kind::String && (call.owner.token >> 24) == 2);
            CHECK(sig.parameters == std::vector<Type>(1, Type{Kind::I32}));
            break;
        case Builtin::DelegateEnumerate:
            CHECK(!sig.instance && sig.result.kind == Kind::DelegateEnumerator);
            CHECK(sig.parameters == std::vector<Type>(1, Type{Kind::Delegate}));
            break;
        case Builtin::Buffer: {
            CHECK(!sig.instance && sig.result.kind == Kind::I32 && sig.parameters.size() == 2);
            CHECK(sig.parameters[0].kind == Kind::PrimitiveArray && sig.parameters[1].kind == Kind::I32);
            const auto declaration = t.blob(t.get(10, row, 2));
            reject_byte(module, token, declaration.offset + 2, 8); // GetByte returns U1, not I4
            break;
        }
        case Builtin::Dynamic: {
            if (t.string(t.get(10, row, 1)) == "Lambda") {
                CHECK((token >> 24) == 43 && !sig.instance && sig.parameters.size() == 2);
                CHECK(sig.result.kind == Kind::DynamicHandle);
                break;
            }
            if ((token >> 24) == 43) {
                CHECK(sig.instance && sig.parameters.size() == 2 && sig.result.kind == Kind::DynamicHandle);
                CHECK(sig.parameters[0].kind == Kind::DynamicHandle && sig.parameters[1].kind == Kind::ObjectArray);
                const auto spec = t.blob(t.get(43, token & 0xffffff, 1));
                CHECK(bytes.at(spec.offset + spec.size - 1) == 8);
                reject_byte(module, token, spec.offset + spec.size - 1, 9); // pin the exact Func result
                break;
            }
            if ((parent & 7) == 4) {
                const bool update = t.string(t.get(10, row, 1)) == "get_Update";
                CHECK(sig.instance == update && sig.parameters.size() == (update ? 0u : 1u));
                break;
            }
            CHECK(!sig.instance && sig.result.kind == Kind::DynamicHandle && sig.parameters.size() == 2);
            CHECK(sig.parameters[0].kind == Kind::I32 && sig.parameters[1].kind == Kind::String);
            const auto declaration = t.blob(t.get(10, row, 2));
            const auto flags = declaration.offset + declaration.size - 2;
            reject_byte(module, token, flags, bytes.at(flags) ^ 4); // different enum identity
            break;
        }
        case Builtin::SpanOperation: {
            if (!sig.parameters.empty() && (sig.parameters.front().kind == Kind::ByteArray ||
                                             sig.parameters.front().kind == Kind::ReadOnlyByteSpan)) {
                const bool window = sig.parameters.front().kind == Kind::ByteArray;
                CHECK(!sig.instance && sig.parameters.size() == (window ? 3u : 2u));
                CHECK(sig.result.kind == (window ? Kind::ByteSpan : Kind::I32));
                CHECK(call.id == static_cast<uint32_t>(window ? SpanOp::AsSpan : SpanOp::BinarySearch));
                CHECK(sig.parameters[1].kind == Kind::I32 && sig.parameters.back().kind == Kind::I32);
                const auto spec = t.blob(t.get(43, token & 0xffffffu, 1));
                reject_byte(module, token, spec.offset + spec.size - 1, 4); // SByte instead of Byte
                break;
            }
            // The final MethodSpec argument must be IComparer<Int32> itself.
            // A different closed interface argument cannot reuse this call.
            const auto spec = t.blob(t.get(43, token & 0xffffff, 1));
            CHECK(!sig.parameters.empty() && sig.parameters.back().kind == Kind::IntComparer);
            const auto last = spec.offset + spec.size - 1;
            CHECK(bytes.at(last) == 8);
            reject_byte(module, token, last, 9);
            break;
        }
        case Builtin::MemoryView: {
            if (sig.result.kind == Kind::ByteMemory) {
                CHECK(sig.parameters.size() == 3 && sig.parameters.front().kind == Kind::ByteArray);
                const auto spec = t.blob(t.get(43, token & 0xffffffu, 1));
                reject_byte(module, token, spec.offset + 2, 4);
                break;
            }
            if (sig.result.kind == Kind::CharMemory) {
                CHECK(sig.parameters == std::vector<Type>(1, Type{Kind::CharArray}));
            } else if (!sig.instance) {
                CHECK(sig.result.kind == Kind::Memory);
                CHECK(sig.parameters == std::vector<Type>(1, Type{Kind::Array}));
            }
            break;
        }
        case Builtin::ValueTuple: {
            const auto spec = t.blob(t.get(43, token & 0xffffff, 1));
            const auto arity = bytes.at(spec.offset + 1);
            if (arity > 8) {
                CHECK((arity == 9 || arity == 21) && sig.result.kind == Kind::Tuple && sig.result.token == arity);
                CHECK(sig.parameters == std::vector<Type>(1, Type{Kind::ValueTuple, arity}));
                reject_byte(module, token, spec.offset + spec.size - 1, 9);
            }
            break;
        }
        case Builtin::Interpolated: {
            const auto spec = t.blob(t.get(43, token & 0xffffff, 1));
            const auto tag = bytes.at(spec.offset + 2);
            CHECK(sig.instance && sig.result.kind == Kind::Void && sig.parameters.size() == 1);
            CHECK(sig.parameters[0].kind == (tag == 0x0e ? Kind::String : Kind::I32));
            reject_byte(module, token, spec.offset + 2, 0x1c); // Object is not a supported format argument
            break;
        }
        case Builtin::CharSpan: {
            CHECK(!sig.instance && sig.result.kind == Kind::CharSpan && !sig.parameters.empty());
            CHECK(sig.parameters[0].kind == Kind::CharArray);
            const auto spec = t.blob(t.get(43, token & 0xffffff, 1));
            reject_byte(module, token, spec.offset + 2, 7); // UInt16 and Char have the same width
            break;
        }
        default: break;
        }
    };
    uint32_t wrapper_name = 0;
    unsigned messages = 0, names = 0, serialized = 0;
    for (const auto& method : image.methods) {
        if (method.type == "SerializationForward" && method.name == ".ctor") {
            const auto call = bind_call(module, method.token);
            CHECK(call.builtin == Builtin::ExceptionCtor && call.owner.kind == Kind::Exception);
            CHECK(call.method == method.token && call.owner.token == module.owners.at(method.token));
            CHECK(call.id == static_cast<uint32_t>(ExceptionOp::Deserialize));
            const auto& args = call.signature.parameters;
            CHECK(args.size() == 2 && args.front().kind == Kind::SerializationInfo);
            CHECK(args.back().kind == Kind::StreamingContext);
            const auto at = method.il_offset + 3;
            CHECK(bytes.at(at) == 0x28);
            const auto base = metadata::ByteReader(bytes).read32(at + 1);
            CHECK((base >> 24) == 10);
            rejected(module, base, 5);
            rejected(module, base, 5, method.token); // caller identity alone cannot grant family access
            reject_byte(module, method.token, at, 0x73); // newobj in place of the direct base call
            reject_byte(module, method.token, at - 1, 0x03); // duplicate info instead of context
            ++serialized;
            continue;
        }
        if (method.type == "SecondSerializationForward" && method.name == ".ctor") {
            rejected(module, method.token, 5);
            ++serialized;
            continue;
        }
        if (method.type == "MessageForward" && method.name == ".ctor") {
            const auto call = bind_call(module, method.token);
            CHECK(call.builtin == Builtin::ExceptionCtor && call.owner.kind == Kind::Exception);
            CHECK(call.owner.token == module.owners.at(method.token));
            const auto& args = call.signature.parameters;
            CHECK((args.size() == 1 || args.size() == 2) && args[0].kind == Kind::String);
            if (args.size() == 2) CHECK(args[1].kind == Kind::Exception);
            reject_byte(module, method.token, method.il_offset + 1, 0x02); // this instead of message
            messages |= 1u << (args.size() - 1);
            continue;
        }
        if (method.type == "ParameterForward" && method.name == ".ctor") {
            rejected(module, method.token, 5);
            ++names;
            continue;
        }
        if (method.type != "BindExtensions") continue;
        const auto it = cases.find(method.name);
        CHECK(it != cases.end());
        const auto end = method.il_offset + method.il_size;
        CHECK(method.il_size >= 6 && bytes.at(end - 1) == 0x2a);
        const auto at = end - (method.name == "MakeReference" ? 7u : 6u);
        CHECK(at >= method.il_offset && (bytes.at(at) == 0x28 || bytes.at(at) == 0x6f || bytes.at(at) == 0x73));
        const auto token = metadata::ByteReader(bytes).read32(at + 1);
        wrapper_name = t.get(2, module.owners.at(method.token) & 0xffffff, 1);
        try {
            if (method.name == "AbsLong") check_abs_signature(module, token, 0x0a); // Int64
            if (method.name == "Scalar") {
                // Rune(Int32) now resolves through CoreLib, as does Math.Abs above.
                const auto row = token & 0xffffffu;
                CHECK(bytes.at(at) == 0x73 && token >> 24 == 10 && row && row <= t.count(10));
                const auto parent = t.get(10, row, 0);
                CHECK((parent & 7) == 1 && runtime_type(module, parent >> 3, "Rune", "System.Text"));
                CHECK(t.string(t.get(10, row, 1)) == ".ctor");
                const auto sig = t.blob(t.get(10, row, 2));
                CHECK(Shape(module, sig).end({0x20, 1, 1, 8}));
                const auto scope = t.get(1, parent >> 3, 0);
                CHECK((scope & 3) == 2);
                reject_byte(module, token, t.offset(35, scope >> 2, 0), 9);
                reject_byte(module, token, sig.offset + 3, 5); // Byte argument
                reject_index(module, token, t.offset(10, row, 1), wrapper_name);
            }
            if (method.name == "Interval") {
                // TimeSpan.FromTicks(Int64) now resolves through CoreLib.
                const auto row = token & 0xffffffu;
                CHECK(bytes.at(at) == 0x28 && token >> 24 == 10 && row && row <= t.count(10));
                const auto parent = t.get(10, row, 0);
                CHECK((parent & 7) == 1 && runtime_type(module, parent >> 3, "TimeSpan"));
                CHECK(t.string(t.get(10, row, 1)) == "FromTicks");
                const auto sig = t.blob(t.get(10, row, 2));
                Shape shape(module, sig);
                CHECK(shape.take({0, 1, 0x11}) && shape.runtime("TimeSpan") && shape.end({10}));
                const auto scope = t.get(1, parent >> 3, 0);
                CHECK((scope & 3) == 2);
                reject_byte(module, token, t.offset(35, scope >> 2, 0), 9);
                reject_byte(module, token, sig.offset + sig.size - 1, 8); // Int32 argument
                reject_index(module, token, t.offset(10, row, 1), wrapper_name);
            }
            check(token, it->second, wrapper_name);
            if (method.name == "NestedReferences" || method.name == "ClassReferences" ||
                method.name == "ArrayReferences" || method.name == "PairReferences" || method.name == "EnumReferences") {
                const auto op = method.name == "EnumReferences" ? RuntimeHelperOp::NoReferences : RuntimeHelperOp::HasReferences;
                CHECK(bind_call(module, token).id == static_cast<uint32_t>(op));
            }
            if (method.name == "DomainText" || method.name == "ContextText") {
                check_domain_override(module, token, method.name == "DomainText");
            }
        } catch (const ir::Error&) {
            std::cerr << "unexpected rejection in wrapper " << method.name << '\n';
            throw;
        }
        cases.erase(it);
    }
    CHECK(cases.empty() && wrapper_name && messages == 3 && names == 1 && serialized == 2);
    unsigned finalizers = 0;
    for (uint32_t row = 1; row <= t.count(10); ++row) {
        if (t.string(t.get(10, row, 1)) != "Finalize") continue;
        check(0x0a000000 | row, Builtin::ObjectFinalize, wrapper_name);
        ++finalizers;
    }
    CHECK(finalizers == 1);
    std::cout << "Extension dispatch and rejections OK\n";
}

void verify_delegate_members(const char* path) {
    std::ifstream file(path, std::ios::binary);
    CHECK(file.good());
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    const Module module(image);
    const auto& t = module.tables;
    unsigned shapes[2]{};
    for (uint32_t row = 1; row <= t.count(10); ++row) {
        const auto parent = t.get(10, row, 0);
        if ((parent & 7u) != 1) continue;
        const auto base = runtime_type(module, parent >> 3, "Delegate");
        if (!base && !runtime_type(module, parent >> 3, "MulticastDelegate")) continue;
        const auto name = t.string(t.get(10, row, 1));
        if (name != ".ctor" && name != "GetObjectData" && name != "GetMethodImpl" &&
            name != "CombineImpl" && name != "RemoveImpl" && name != "DynamicInvokeImpl") continue;
        const auto token = 0x0a000000u | row;
        const auto call = bind_call(module, token);
        CHECK(call.owner.kind == Kind::Delegate && call.method == token && call.signature.instance);
        const auto& args = call.signature.parameters;
        const auto result = call.signature.result.kind;
        auto& flags = shapes[base ? 0 : 1];
        if (name == ".ctor") {
            CHECK(call.builtin == Builtin::DelegateBaseCtor && result == Kind::Void && args.size() == 2);
            CHECK(args[1].kind == Kind::String && (args[0].kind == Kind::Object || args[0].kind == Kind::RuntimeType));
            flags |= args[0].kind == Kind::Object ? 1u : 2u;
        } else if (name == "GetObjectData") {
            CHECK(call.builtin == Builtin::DelegateSerialize && result == Kind::Void && args.size() == 2);
            CHECK(args[0].kind == Kind::SerializationInfo && args[1].kind == Kind::StreamingContext);
            flags |= 4;
        } else {
            CHECK(call.builtin == Builtin::DelegateFamily);
            if (name == "GetMethodImpl") {
                CHECK(result == Kind::MethodInfo && args.empty());
                flags |= 8;
            } else if (name == "DynamicInvokeImpl") {
                CHECK(base && result == Kind::Object && args == std::vector<Type>(1, Type{Kind::ObjectArray}));
                flags |= 16;
            } else {
                CHECK(result == Kind::Delegate && args == std::vector<Type>(1, Type{Kind::Delegate}));
                flags |= name == "CombineImpl" ? 32u : 64u;
            }
        }
        const auto blob = t.blob(t.get(10, row, 2));
        reject_byte(module, token, blob.offset, 0); // no instance
        reject_byte(module, token, blob.offset + 2, 9); // wrong result
    }
    CHECK(shapes[0] == 127 && shapes[1] == 111);
    std::cout << "Protected delegate signatures and rejections OK\n";
}
void verify_async(const char* path) {
    std::ifstream file(path, std::ios::binary);
    CHECK(file.good());
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    const Module module(image);
    const auto& t = module.tables;
    CHECK(check_machine_metadata(module));
    std::map<std::string_view, AsyncOp> source = {
        {"Signal", AsyncOp::SourceCtor}, {"Completion", AsyncOp::SourceTask},
        {"Complete", AsyncOp::SetResult}, {"TryComplete", AsyncOp::TrySetResult},
        {"New", AsyncOp::SourceCtor}, {"WithState", AsyncOp::SourceCtor}, {"TaskOf", AsyncOp::SourceTask},
        {"Set", AsyncOp::SetResult}, {"TrySet", AsyncOp::TrySetResult},
        {"Fault", AsyncOp::SetException}, {"TryFault", AsyncOp::TrySetException},
        {"Cancel", AsyncOp::SetCanceled}, {"TryCancel", AsyncOp::TrySetCanceled}, {"WithToken", AsyncOp::TrySetCanceled}
    };
    unsigned unsupported = 0;
    for (const auto& method : image.methods) {
        if (method.type != "AsyncBindings" || method.name == "Direct" || method.name == "Configured") continue;
        const auto end = method.il_offset + method.il_size;
        CHECK(method.il_size >= 6 && bytes.at(end - 1) == 0x2a);
        const auto token = metadata::ByteReader(bytes).read32(end - 5);
        if (method.name == "WrongResult") {
            rejected(module, token, 5);
            ++unsupported;
            continue;
        }
        const auto op = source.at(method.name);
        source.erase(method.name);
        const auto call = bind_call(module, token);
        CHECK(call.owner.kind == Kind::TaskSource && call.signature.instance);
        CHECK(call.builtin == (op == AsyncOp::SourceCtor ? Builtin::AsyncSourceCtor : Builtin::AsyncOperation));
        CHECK(call.id == static_cast<uint32_t>(op));
        if (method.name == "WithToken") CHECK(call.signature.parameters == std::vector<Type>(1, Type{Kind::CancelToken}));
        const auto decl = t.blob(t.get(10, token & 0xffffffu, 2));
        if (method.name == "WithState") {
            CHECK(call.signature.parameters == std::vector<Type>(1, Type{Kind::Object}));
            reject_byte(module, token, decl.offset + 3, 0x0e); // String cannot replace Object
        }
        // The constructor and SetCanceled share a blob with the generated
        // MoveNext MethodDefs. Change only the MemberRef's signature index.
        reject_index(module, token, t.offset(10, token & 0xffffffu, 2),
                     t.get(6, method.token & 0xffffffu, 4));
        if (op == AsyncOp::SetResult || op == AsyncOp::TrySetResult) {
            if (call.owner.token == 1) {
                CHECK(call.signature.parameters.empty() && decl.size == 3);
            } else {
                CHECK(call.signature.parameters == std::vector<Type>(1, Type{Kind::I32}) && decl.size == 5);
                reject_byte(module, token, decl.offset + 3, 0x1e);
            }
        }
    }
    CHECK(source.empty() && unsupported == 1);
    std::set<AsyncOp> operations;
    for (uint32_t row = 1; row <= t.count(10); ++row) {
        const auto parent = t.get(10, row, 0);
        if ((parent & 7) != 4) continue;
        const auto name = t.string(t.get(10, row, 1));
        if (name == ".ctor" || name == "SetCanceled" || name.substr(0, 3) == "Try") continue;
        const auto token = 0x0a000000u | row;
        if (name == "Start" || name == "AwaitUnsafeOnCompleted" || name == "SetStateMachine") {
            rejected(module, token, 5);
            continue;
        }
        const auto call = bind_call(module, token);
        if (call.builtin != Builtin::AsyncOperation || call.owner.kind == Kind::TaskSource) continue;
        operations.insert(static_cast<AsyncOp>(call.id));
        const auto owner = t.blob(t.get(27, parent >> 3, 0));
        reject_byte(module, token, owner.offset + owner.size - 1, 9);
    }
    for (const auto op : {AsyncOp::Create, AsyncOp::BuilderTask, AsyncOp::BuilderSetException,
                          AsyncOp::BuilderSetResult, AsyncOp::ConfigureAwait, AsyncOp::GetAwaiter,
                          AsyncOp::GetResult, AsyncOp::IsCompleted}) CHECK(operations.count(op));
    std::set<uint32_t> started, awaited;
    std::set<uint32_t> awaiter_types;
    std::map<uint32_t, size_t> awaiter_instantiations;
    for (uint32_t row = 1; row <= t.count(43); ++row) {
        const auto token = 0x2b000000u | row;
        const auto call = bind_call(module, token);
        if (call.builtin == Builtin::TaskValue) continue; // Task.WhenAll and Task.WhenAny
        CHECK(call.builtin == Builtin::AsyncOperation && call.method == token && call.owner.kind == Kind::AsyncBuilder);
        CHECK(call.signature.instance && call.signature.result.kind == Kind::Void);
        const auto& args = call.signature.parameters;
        CHECK(!args.empty() && args.back().kind == Kind::AsyncMachineAddress);
        const auto machine = args.back().token;
        CHECK(async_move_next(module, machine));
        const auto spec = t.blob(t.get(43, row, 1));
        if (call.id == static_cast<uint32_t>(AsyncOp::Start)) {
            CHECK(args.size() == 1 && started.insert(machine).second);
        } else {
            CHECK(call.id == static_cast<uint32_t>(AsyncOp::AwaitUnsafeOnCompleted));
            CHECK(args.size() == 2 && awaited.insert(machine).second);
            CHECK(args.front().kind == Kind::TaskAwaiterAddress || args.front().kind == Kind::ConfiguredAwaiterAddress);
            const auto tag = args.front().kind == Kind::ConfiguredAwaiterAddress ? 6u : args.front().token;
            CHECK(awaiter_types.insert(tag).second);
            awaiter_instantiations[token] = spec.offset + spec.size - 1;
            if (tag == 0 || tag == 5) reject_byte(module, token, spec.offset + (tag == 0 ? 2 : 3), 0x12);
            else reject_byte(module, token, spec.offset + spec.size - 3, 9);
        }
        reject_byte(module, token, spec.offset + spec.size - 2, 0x12); // class instead of valuetype
        const auto decl = t.blob(t.get(10, t.get(43, row, 0) >> 1, 2));
        reject_byte(module, token, decl.offset + decl.size - 2, 0x13); // !n instead of !!n
    }
    CHECK(started.size() == 6 && started == awaited);
    CHECK(awaiter_types == std::set<uint32_t>({0, 1, 2, 4, 5, 6}));
    // The local machines are valid, but they store different awaiter types.
    // The tiny assembly uses one-byte TypeDefOrRefEncoded values.
    for (const auto& [token, offset] : awaiter_instantiations) {
        for (const auto alternate : awaited) {
            const auto coded = (alternate & 0xffffffu) << 2;
            CHECK(coded < 0x80);
            if (coded != bytes.at(offset)) reject_byte(module, token, offset, static_cast<uint8_t>(coded));
        }
    }
    std::cout << "Async source, builder, awaiter and MethodSpec checks OK\n";
}

}  // namespace

int main(int argc, char** argv) try {
    if (argc == 3 && std::string_view(argv[1]) == "--string-ranges") {
        verify(argv[2], true, true);
        return 0;
    }
    CHECK(argc == 6);
    verify(argv[1], false);
    verify(argv[2], true);
    verify_extensions(argv[3]);
    verify_delegate_members(argv[4]);
    verify_async(argv[5]);
    return 0;
} catch (const novaclr::ir::Error& error) {
    std::cerr << "bind error " << std::hex << error.token << " " << error.reason << '\n';
    return 1;
} catch (const novaclr::metadata::ParseError& error) {
    std::cerr << "parse error " << error.offset << " " << error.reason << '\n';
    return 1;
}
