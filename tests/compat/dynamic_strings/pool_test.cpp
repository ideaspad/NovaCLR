#include "vm/typed/strings.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace novaclr::vm::typed;

#define CHECK(expr) do { if (!(expr)) { \
    std::fprintf(stderr, "pool_test.cpp:%d: %s\n", __LINE__, #expr); \
    std::exit(EXIT_FAILURE); \
} } while (0)

namespace {

template<class Action>
void expect(int32_t status, const char* reason, Action action) {
    try {
        action();
        CHECK(false);
    } catch (const StorageError& e) {
        CHECK(e.status == status && std::strstr(e.reason, reason));
    }
}

}  // namespace

int main() {
    Plan plan;
    plan.literals = {
        {0x70000001, {u'A', 0, u'B'}},
        {0x70000009, {u'A', 0, u'B'}},
        {0x70000011, {u'A', 0}},
        {0x70000017, u"B"},
        {0x7000001b, u""},
        {0x7000001d, {0xd83d, 0xde80}},
    };
    StringPool pool(plan);
    const auto literal = pool.literal(0x70000001);
    const auto left = pool.literal(0x70000011);
    const auto right = pool.literal(0x70000017);
    const auto empty = pool.literal(0x7000001b);
    const auto pair = pool.literal(0x7000001d);
    CHECK(literal && literal == pool.literal(0x70000009));
    CHECK(pool.equal(0, 0) && !pool.equal(empty, 0) && !pool.equal(0, left));
    CHECK(pool.concat(0, 0) == empty && pool.concat(empty, 0) == empty);
    CHECK(pool.concat(left, 0) == left && pool.concat(empty, right) == right);
    CHECK(pool.substring(literal, 3) == empty && pool.substring(literal, 1, 0) == empty);
    CHECK(pool.substring(pair, 0) == pair && pool.substring(pair, 0, 2) == pair);
    const auto suffix = pool.substring(pair, 1);
    CHECK(pool.index_of(suffix, 0xde80) == 0 && pool.index_of(suffix, 0xd83d) == -1);
    CHECK(pool.index_of(literal, 0) == 1 && pool.index_of(literal, u'B') == 2);
    const auto joined = pool.concat(left, right);
    const auto& saved = pool.text(joined);
    CHECK(joined != literal && pool.equal(joined, literal));
    CHECK(joined != pool.concat(left, right));
    const auto prefix = pool.substring(joined, 0, 2);
    CHECK(prefix != left && pool.equal(prefix, left));
    CHECK(pool.substring(joined, 0, 3) == joined);
    CHECK(pool.concat(joined, empty) == joined);

    {
        Plan second;
        second.literals = {{0x70000001, {u'A', 0, u'B'}}, {0x70000025, u"B"},
                           {0x70000029, u"BB"}};
        pool.attach(second);
        pool.attach(second);
        second.literals.at(0x70000001) = u"changed";
        expect(3, "conflicting", [&] { pool.attach(second); });
    }
    CHECK(pool.literal(0x70000001) == literal && pool.literal(0x70000025) == right);
    const auto two = pool.literal(0x70000029);
    CHECK(pool.text(two) == u"BB" && pool.equal(joined, literal));
    CHECK(pool.invoke(Builtin::StringConcat, 0, {empty, right, 0, 0}) == right);
    CHECK(pool.invoke(Builtin::StringConcat, 0, {right, right, 0}) != two);
    CHECK(pool.invoke(Builtin::StringToString, joined, {}) == joined);
    CHECK(pool.invoke(Builtin::StringIndexOf, right, {0}) == UINT32_MAX);
    CHECK(pool.invoke(Builtin::StringLastIndexOf, two, {u'B'}) == 1);
    // The original ten range cases now run in StringCharRange.cs against
    // the linked CoreLib. No bounds may reach either single-Char VM slot.
    for (auto op : {Builtin::StringIndexOf, Builtin::StringLastIndexOf}) {
        expect(3, "invalid typed string arguments", [&] { pool.invoke(op, two, {u'B', 1}); });
        expect(3, "invalid typed string arguments", [&] { pool.invoke(op, two, {u'B', 1, 1}); });
    }
    const auto removed = pool.invoke(Builtin::StringReplace, two, {right, 0});
    CHECK(pool.equal(removed, empty) && removed != empty);
    CHECK(pool.invoke(Builtin::StringReplace, two, {right, right}) == two);
    CHECK(pool.invoke(Builtin::StringReplace, two, {two, two}) != two);
    CHECK(pool.invoke(Builtin::StringStartsWith, literal, {left, 4}) == 1);
    CHECK(pool.invoke(Builtin::StringEndsWith, literal, {left, 4}) == 0);
    CHECK(pool.invoke(Builtin::StringIndexOfString, joined, {right, 1, 2, 4}) == 2);
    CHECK(pool.invoke(Builtin::StringIndexOfString, joined, {right, 1, 1, 4}) == UINT32_MAX);
    const auto three = pool.concat(two, right);
    const auto last = Builtin::StringLastIndexOfString;
    CHECK(pool.invoke(last, three, {two, 4}) == 1);
    CHECK(pool.invoke(last, three, {two, 1, 4}) == 0);
    CHECK(pool.invoke(last, three, {two, 3, 2, 4}) == UINT32_MAX);
    CHECK(pool.invoke(last, three, {two, 3, 3, 4}) == 1);
    CHECK(pool.invoke(last, three, {empty, 1, 0, 4}) == 2);
    CHECK(pool.invoke(last, empty, {empty, UINT32_MAX, UINT32_MAX, 4}) == 0);
    CHECK(pool.invoke(last, empty, {right, 0, UINT32_MAX, 4}) == UINT32_MAX);
    CHECK(pool.invoke(Builtin::StringEqualsOrdinal, 0, {joined, literal, 4}));
    CHECK(pool.invoke(Builtin::StringEqualsOrdinal, joined, {literal, 4}));
    CHECK(pool.invoke(Builtin::StringContainsOrdinal, literal, {left, 4}));
    CHECK(pool.invoke(Builtin::StringContainsCharOrdinal, literal, {0, 4}));
    CHECK(pool.invoke(Builtin::StringStartsWithChar, pair, {0xd83d}));
    CHECK(pool.invoke(Builtin::StringEndsWithChar, pair, {0xde80}));
    CHECK(!pool.invoke(Builtin::StringStartsWithChar, empty, {0}));
    for (auto op : {Builtin::StringIsNullOrWhiteSpace, Builtin::StringIsNullOrEmpty}) {
        expect(3, "retired string predicate slot", [&] { pool.invoke(op, 0, {0}); });
        expect(3, "retired string predicate slot", [&] { pool.invoke(op, 0, {joined}); });
    }
    expect(6, "ArgumentOutOfRangeException", [&] { pool.invoke(last, empty, {right, 1, 4}); });
    expect(6, "ArgumentOutOfRangeException", [&] { pool.invoke(last, three, {right, 0, 2, 4}); });
    expect(6, "ArgumentNullException", [&] { pool.invoke(last, three, {0, UINT32_MAX, 4}); });
    expect(6, "NullReferenceException", [&] { pool.invoke(Builtin::StringEqualsOrdinal, 0, {0, 4}); });
    CHECK(pool.invoke(last, joined, {empty, 2, 3, 5}) == 3);
    CHECK(pool.invoke(Builtin::StringCompare, 0, {two, right, 4}) == u'B');
    expect(3, "arguments", [&] { pool.invoke(Builtin::StringCompareOrdinal, 0, {two, right}); });
    expect(5, "unknown typed string", [&] { pool.invoke(static_cast<Builtin>(0x1f), literal, {right}); });
    CHECK(pool.invoke(Builtin::StringCompare, 0, {two, 0, right, 0, INT32_MAX, 4}) == 1);
    CHECK(pool.invoke(Builtin::StringCompare, 0, {right, pool.create(u"b"), 5}) == 0);
    expect(6, "ArgumentException", [&] { pool.invoke(Builtin::StringCompare, 0, {right, right, 6}); });
    expect(5, "Ordinal", [&] { pool.invoke(Builtin::StringIndexOfString, right, {right, 3}); });
    expect(3, "arguments", [&] { pool.invoke(Builtin::StringConcat, 0, {right}); });
    CHECK(pool.invoke(Builtin::StringStartsWith, literal, {pool.create(u"a"), 5}));
    const auto deseret = pool.create(u"\U00010428x");
    CHECK(pool.invoke(Builtin::StringIndexOfString, deseret, {pool.create(u"\U00010400X"), 5}) == 0);
    CHECK(pool.invoke(last, deseret, {pool.create(std::u16string{0xdc28, u'X'}), 5}) == 1);
    CHECK(!pool.invoke(Builtin::StringContainsCharOrdinal, pool.create(u"\u017F"), {u'S', 5}));
    expect(5, "Ordinal", [&] { pool.invoke(Builtin::StringEndsWith, literal, {left, 0}); });
    expect(6, "ArgumentNullException", [&] { pool.invoke(Builtin::StringContainsOrdinal, literal, {0, 4}); });
    expect(6, "ArgumentException", [&] { pool.invoke(Builtin::StringReplace, literal, {empty, 0}); });
    expect(6, "NullReferenceException", [&] { pool.invoke(Builtin::StringInstanceEquals, 0, {0}); });
    {
        Plan repeated;
        repeated.literals.emplace(0x70000001, std::u16string(65536, u'A') + u'B');
        repeated.literals.emplace(0x70020005, std::u16string(32768, u'A') + u'B');
        repeated.literals.emplace(0x70030009, std::u16string(32768, u'A') + u'C');
        StringPool search;
        search.attach(repeated);
        const auto source = search.literal(0x70000001);
        const auto match = search.literal(0x70020005);
        const auto miss = search.literal(0x70030009);
        CHECK(search.invoke(Builtin::StringContainsOrdinal, source, {match, 4}));
        CHECK(!search.invoke(Builtin::StringContainsOrdinal, source, {miss, 4}));
        CHECK(search.invoke(last, source, {match, 4}) == 32768);
        CHECK(search.invoke(last, source, {miss, 4}) == UINT32_MAX);
        CHECK(search.invoke(Builtin::StringReplace, source, {miss, 0}) == source);
        const auto cut = search.invoke(Builtin::StringReplace, source, {match, 0});
        CHECK(search.text(cut) == std::u16string(32768, u'A'));
    }
    expect(3, "literal", [&] { pool.literal(0); });
    expect(3, "reference", [&] { pool.text(1); });
    expect(3, "reference", [&] { pool.equal(0, UINT32_MAX); });
    expect(3, "reference", [&] { pool.concat(UINT32_MAX, empty); });
    expect(6, "NullReferenceException", [&] { pool.substring(0, -1, -1); });
    expect(6, "NullReferenceException", [&] { pool.index_of(0, 0); });
    for (const auto bad : {INT32_MIN, -1, 4, INT32_MAX}) {
        expect(6, "ArgumentOutOfRangeException", [&] { pool.substring(joined, bad); });
        expect(6, "ArgumentOutOfRangeException", [&] { pool.substring(joined, bad, 0); });
        expect(6, "ArgumentOutOfRangeException", [&] { pool.substring(joined, 1, bad); });
    }
    expect(6, "ArgumentOutOfRangeException", [&] { pool.substring(joined, 3, 1); });

    CHECK(pool.invoke(Builtin::StringRemove, joined, {3}) == joined);
    const auto another_empty = pool.invoke(Builtin::StringReplace, joined, {literal, 0});
    CHECK(removed != another_empty && pool.equal(removed, another_empty));
    CHECK(pool.invoke(Builtin::StringInsert, removed, {0, another_empty}) == another_empty);
    CHECK(pool.invoke(Builtin::StringRemove, removed, {0}) == empty);
    CHECK(pool.invoke(Builtin::StringRemove, removed, {0, 0}) == removed);
    CHECK(pool.invoke(Builtin::StringTrim, removed, {}) == removed);
    CHECK(pool.invoke(Builtin::StringPadLeft, removed, {0}) == removed);
    CHECK(pool.invoke(Builtin::StringRemove, joined, {0, 3}) == empty);
    CHECK(pool.invoke(Builtin::StringRemove, joined, {1, 0}) == joined);
    CHECK(pool.text(pool.invoke(Builtin::StringRemove, joined, {1, 1})) == u"AB");
    CHECK(pool.invoke(Builtin::StringInsert, empty, {0, joined}) == joined);
    CHECK(pool.invoke(Builtin::StringInsert, joined, {1, empty}) == joined);
    CHECK(pool.text(pool.invoke(Builtin::StringInsert, pair, {1, right})) ==
          std::u16string({0xd83d, u'B', 0xde80}));
    CHECK(pool.invoke(Builtin::StringPadLeft, joined, {3}) == joined);
    CHECK(pool.text(pool.invoke(Builtin::StringPadRight, right, {3})) == u"B  ");
    CHECK(pool.text(pool.invoke(Builtin::StringPadLeft, right, {3, 0})) ==
          std::u16string({0, 0, u'B'}));
    CHECK(pool.invoke(Builtin::StringTrim, two, {u'B'}) == empty);
    CHECK(pool.invoke(Builtin::StringTrim, joined, {}) == joined);
    const auto padded = pool.invoke(Builtin::StringPadRight, joined, {5, 0x3000});
    CHECK(pool.invoke(Builtin::StringTrimStart, padded, {}) == padded);
    CHECK(pool.equal(pool.invoke(Builtin::StringTrimEnd, padded, {}), joined));
    expect(6, "ArgumentNullException", [&] {
        pool.invoke(Builtin::StringInsert, joined, {UINT32_MAX, 0});
    });
    expect(6, "ArgumentOutOfRangeException", [&] {
        pool.invoke(Builtin::StringRemove, joined, {2, UINT32_MAX});
    });
    expect(6, "ArgumentOutOfRangeException", [&] {
        pool.invoke(Builtin::StringPadLeft, joined, {UINT32_MAX});
    });
    expect(7, "budget", [&] { pool.invoke(Builtin::StringPadRight, right, {INT32_MAX}); });

    auto value = right;
    for (int i = 0; i < 21; ++i) {
        value = pool.concat(value, value);
    }
    expect(7, "budget", [&] { pool.concat(value, value); });
    expect(7, "budget", [&] { pool.invoke(Builtin::StringInsert, value, {1, value}); });
    expect(7, "budget", [&] { pool.invoke(Builtin::StringReplace, value, {right, value}); });
    expect(7, "budget", [&] { pool.invoke(Builtin::StringConcat, 0, {value, value, value, value}); });
    CHECK(pool.text(value).size() == (1u << 21));
    CHECK(&pool.text(joined) == &saved && saved == pool.text(literal));
    CHECK(pool.equal(pool.concat(left, right), literal));
    std::puts("TASK-032 string pool OK");
}
