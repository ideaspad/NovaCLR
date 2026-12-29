#include "vm/typed/char_span.h"
#include "vm/typed/linked_string_edit.h"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::vm::typed;

void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

struct TraceStats {
    uint32_t enters = 0;
    uint32_t returns = 0;
    uint32_t unwinds = 0;
    uint32_t services = 0;
    uint32_t throws = 0;
    uint32_t qcalls = 0;
    uint32_t memmoves = 0;
    uint32_t seq_eqs = 0;
    uint32_t max_depth = 0;
    uint32_t cur_depth = 0;

    LinkedStringEdit::Trace make() {
        return [this](const Method&, const Instruction&, const Method& callee, const char* ev) {
            if (!ev) return;
            const std::string_view e(ev);
            if (e == "enter") {
                ++enters;
                ++cur_depth;
                max_depth = std::max(max_depth, cur_depth);
                if (callee.type == "System.SpanHelpers" && callee.name == "Memmove") ++memmoves;
                if (callee.type == "System.SpanHelpers" && callee.name == "SequenceEqual") ++seq_eqs;
            } else if (e == "return") {
                ++returns;
                check(cur_depth > 0, "unbalanced return");
                --cur_depth;
            } else if (e == "unwind") {
                ++unwinds;
                check(cur_depth > 0, "unbalanced unwind");
                --cur_depth;
            } else if (e == "service") {
                ++services;
                if (callee.type == "System.GC" && callee.name == "AllocateNewArray") ++qcalls;
            } else if (e == "throw") {
                ++throws;
            }
        };
    }
};

void probe_copy_to(const LinkedStringEdit& plan) {
    check(plan.copy_to_array(), "expected CopyTo plan");
    StringPool strings;
    Chars chars;
    const auto src = strings.create(std::u16string_view(u"a\0bcd", 5));
    const std::u16string orig(u"UVWXYZ");
    const auto dst = chars.create(orig);

    // Measure exact steps and max depth on a separate copy.
    Chars probe_chars;
    const auto probe_dst = probe_chars.create(orig);
    uint64_t budget = 1000000;
    TraceStats stats;
    plan.execute(src, 1, probe_dst, 2, 3, strings, probe_chars, budget, 32, stats.make(), {});
    const uint64_t used = 1000000 - budget;
    check(used > 10 && stats.enters > 0 && stats.enters == stats.returns && stats.unwinds == 0 &&
          stats.memmoves == 1 && stats.cur_depth == 0, "unexpected CopyTo trace");
    check(probe_chars.array(probe_dst) == std::u16string_view(u"UV\0bcZ", 6), "unexpected CopyTo result");

    // Exhaustive budget cuts 0..used-1: destination array MUST remain untouched.
    for (uint64_t cut = 0; cut < used; ++cut) {
        uint64_t b = cut;
        bool failed = false;
        try {
            plan.execute(src, 1, dst, 2, 3, strings, chars, b, 32, {}, {});
        } catch (const ir::Error& err) {
            check(err.status == 7 && err.image == &plan.image(), "wrong CopyTo budget error");
            failed = true;
        }
        check(failed && chars.array(dst) == orig, "CopyTo leaked partial write on budget cut");
    }

    // Exhaustive depth cuts 0..stats.max_depth: destination MUST remain untouched.
    for (uint32_t d = 0; d <= stats.max_depth; ++d) {
        uint64_t b = 1000000;
        bool failed = false;
        try {
            plan.execute(src, 1, dst, 2, 3, strings, chars, b, d, {}, {});
        } catch (const ir::Error& err) {
            check(err.status == 7 && err.image == &plan.image(), "wrong CopyTo depth error");
            failed = true;
        }
        check(failed && chars.array(dst) == orig, "CopyTo leaked partial write on depth cut");
    }

    // Exact inclusive recovery.
    uint64_t exact_b = used;
    plan.execute(src, 1, dst, 2, 3, strings, chars, exact_b, stats.max_depth + 1, {}, {});
    check(exact_b == 0 && chars.array(dst) == std::u16string_view(u"UV\0bcZ", 6), "CopyTo exact recovery failed");
    std::cout << "CopyTo steps=" << used << " depth=" << (stats.max_depth + 1)
              << " memmoves=" << stats.memmoves << " atomicity=ok\n";
}

void probe_insert(const LinkedStringEdit& plan) {
    check(!plan.copy_to_array(), "unexpected CopyTo flag on Insert");
    StringPool strings;
    Chars chars;
    const auto src = strings.create(u"abcd");
    const auto val = strings.create(std::u16string_view(u"\0X", 2));

    StringPool probe_strings;
    const auto p_src = probe_strings.create(u"abcd");
    const auto p_val = probe_strings.create(std::u16string_view(u"\0X", 2));
    uint64_t budget = 1000000;
    TraceStats stats;
    const auto p_res = plan.execute(p_src, 2, p_val, 0, 0, probe_strings, chars, budget, 32, stats.make(), {});
    const uint64_t used = 1000000 - budget;
    check(used > 10 && stats.enters == stats.returns && stats.memmoves == 3 &&
          probe_strings.text(p_res) == std::u16string_view(u"ab\0Xcd", 6), "unexpected Insert result");

    // Pre-intern CoreLib ldstr literals so only string construction would allocate a new pool ID.
    (void)strings.symbol(u"value");
    const auto last_before = strings.symbol(u"startIndex");
    const auto next_expected = last_before + 1;
    for (uint64_t cut = 0; cut < used; ++cut) {
        uint64_t b = cut;
        bool failed = false;
        try {
            plan.execute(src, 2, val, 0, 0, strings, chars, b, 32, {}, {});
        } catch (const ir::Error& err) {
            check(err.status == 7 && err.image == &plan.image(), "wrong Insert budget error");
            failed = true;
        }
        check(failed, "Insert did not fail on budget cut");
    }
    for (uint32_t d = 0; d <= stats.max_depth; ++d) {
        uint64_t b = 1000000;
        bool failed = false;
        try {
            plan.execute(src, 2, val, 0, 0, strings, chars, b, d, {}, {});
        } catch (const ir::Error& err) {
            check(err.status == 7 && err.image == &plan.image(), "wrong Insert depth error");
            failed = true;
        }
        check(failed, "Insert did not fail on depth cut");
    }
    uint64_t exact_b = used;
    const auto res = plan.execute(src, 2, val, 0, 0, strings, chars, exact_b, stats.max_depth + 1, {}, {});
    check(exact_b == 0 && res == next_expected &&
          strings.text(res) == std::u16string_view(u"ab\0Xcd", 6),
          "Insert leaked StringPool ID or failed recovery");
    std::cout << "Insert steps=" << used << " depth=" << (stats.max_depth + 1)
              << " memmoves=" << stats.memmoves << " atomicity=ok\n";
}

void probe_replace_char(const LinkedStringEdit& plan) {
    StringPool strings;
    Chars chars;
    const auto src = strings.create(std::u16string_view(u"ab\0cd\0ef", 8));

    StringPool probe_strings;
    const auto p_src = probe_strings.create(std::u16string_view(u"ab\0cd\0ef", 8));
    uint64_t budget = 1000000;
    TraceStats stats;
    const auto p_res = plan.execute(p_src, 0, 0xd800u, 0, 0, probe_strings, chars, budget, 32, stats.make(), {});
    const uint64_t used = 1000000 - budget;
    check(used > 10 && stats.enters == stats.returns && stats.memmoves == 1 &&
          probe_strings.text(p_res) == u"ab\xd800" u"cd\xd800" u"ef", "unexpected Replace(char,char) result");

    const auto next_expected = src + 1;
    // Test dense edge cuts (beginning, middle, and final 32 steps right up to ret).
    std::vector<uint64_t> cuts;
    for (uint64_t c = 0; c < std::min<uint64_t>(used, 32); ++c) cuts.push_back(c);
    cuts.push_back(used / 2);
    for (uint64_t c = used > 32 ? used - 32 : 0; c < used; ++c) cuts.push_back(c);
    for (const auto cut : cuts) {
        uint64_t b = cut;
        bool failed = false;
        try {
            plan.execute(src, 0, 0xd800u, 0, 0, strings, chars, b, 32, {}, {});
        } catch (const ir::Error& err) {
            check(err.status == 7 && err.image == &plan.image(), "wrong Replace(char,char) budget error");
            failed = true;
        }
        check(failed, "Replace(char,char) did not fail on budget cut");
    }
    for (uint32_t d = 0; d <= stats.max_depth; ++d) {
        uint64_t b = 1000000;
        bool failed = false;
        try {
            plan.execute(src, 0, 0xd800u, 0, 0, strings, chars, b, d, {}, {});
        } catch (const ir::Error& err) {
            check(err.status == 7 && err.image == &plan.image(), "wrong Replace(char,char) depth error");
            failed = true;
        }
        check(failed, "Replace(char,char) did not fail on depth cut");
    }
    uint64_t exact_b = used;
    const auto res = plan.execute(src, 0, 0xd800u, 0, 0, strings, chars, exact_b, stats.max_depth + 1, {}, {});
    check(exact_b == 0 && res == next_expected &&
          strings.text(res) == u"ab\xd800" u"cd\xd800" u"ef",
          "Replace(char,char) leaked StringPool ID or failed recovery");
    std::cout << "Replace(char,char) steps=" << used << " depth=" << (stats.max_depth + 1)
              << " memmoves=" << stats.memmoves << " atomicity=ok\n";
}

void probe_replace_string(const LinkedStringEdit& plan) {
    StringPool strings;
    Chars chars;
    std::u16string many;
    many.reserve(540);
    for (int i = 0; i < 270; ++i) many += u"ab";
    const auto src = strings.create(many);
    const auto old_s = strings.create(u"ab");
    const auto new_s = strings.create(u"XYZ");

    StringPool probe_strings;
    const auto p_src = probe_strings.create(many);
    const auto p_old = probe_strings.create(u"ab");
    const auto p_new = probe_strings.create(u"XYZ");
    uint64_t budget = 5000000;
    TraceStats stats;
    const auto p_res = plan.execute(p_src, p_old, p_new, 0, 0, probe_strings, chars, budget, 32, stats.make(), {});
    const uint64_t used = 5000000 - budget;
    std::u16string expected;
    expected.reserve(810);
    for (int i = 0; i < 270; ++i) expected += u"XYZ";
    check(used > 100 && stats.enters == stats.returns && stats.qcalls == 1 &&
          stats.seq_eqs >= 270 && stats.memmoves >= 270 && probe_strings.text(p_res) == expected,
          "unexpected Replace(string,string) grow/pool/SequenceEqual trace");

    (void)strings.symbol(u"");
    const auto last_before = strings.symbol(u"oldValue");
    const auto next_expected = last_before + 1;
    std::vector<uint64_t> cuts = {0, 1, 5, 25, used / 4, used / 2, (used * 3) / 4};
    if (used > 64) cuts.push_back(used - 64);
    for (const auto cut : cuts) {
        uint64_t b = cut;
        bool failed = false;
        try {
            plan.execute(src, old_s, new_s, 0, 0, strings, chars, b, 32, {}, {});
        } catch (const ir::Error& err) {
            check(err.status == 7 && err.image == &plan.image(), "wrong Replace(string,string) budget error");
            failed = true;
        }
        check(failed, "Replace(string,string) did not fail on budget cut");
    }
    for (uint32_t d = 0; d <= stats.max_depth; ++d) {
        uint64_t b = 5000000;
        bool failed = false;
        try {
            plan.execute(src, old_s, new_s, 0, 0, strings, chars, b, d, {}, {});
        } catch (const ir::Error& err) {
            check(err.status == 7 && err.image == &plan.image(), "wrong Replace(string,string) depth error");
            failed = true;
        }
        check(failed, "Replace(string,string) did not fail on depth cut");
    }
    uint64_t exact_b = used + 128;
    const auto res = plan.execute(src, old_s, new_s, 0, 0, strings, chars, exact_b, stats.max_depth + 1, {}, {});
    check(exact_b <= 256 && res == next_expected && strings.text(res) == expected,
          "Replace(string,string) leaked StringPool ID or failed recovery");
    std::cout << "Replace(string,string) steps=" << used << " depth=" << (stats.max_depth + 1)
              << " qcalls=" << stats.qcalls << " seq_eqs=" << stats.seq_eqs
              << " memmoves=" << stats.memmoves << " atomicity=ok\n";
}

void probe_null_and_oom(const LinkedStringEdit& copy_to, const LinkedStringEdit& insert,
                        const LinkedStringEdit& rep_char, const LinkedStringEdit& rep_str) {
    StringPool strings;
    Chars chars;
    const auto dst = chars.create(u"abcd");
    const auto ok_str = strings.create(u"x");
    const auto check_null = [&](const LinkedStringEdit& plan, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4) {
        uint64_t b = 100000;
        bool caught = false;
        try {
            plan.execute(0, a1, a2, a3, a4, strings, chars, b, 32, {}, {});
        } catch (const ir::Error& err) {
            check(err.status == 6 && std::string_view(err.reason) == "System.NullReferenceException" &&
                  err.image == &plan.image(), "wrong direct-call null fault");
            caught = true;
        }
        check(caught, "missing direct-call null fault");
    };
    check_null(copy_to, 0, dst, 0, 0);
    check_null(insert, 0, ok_str, 0, 0);
    check_null(rep_char, u'a', u'b', 0, 0);
    check_null(rep_str, ok_str, strings.create(u"y"), 0, 0);

    // OutOfMemoryException_StringTooLong in String.ReplaceHelper (1000 * 2,200,000 > INT32_MAX).
    {
        StringPool oom_pool;
        const auto s_many = oom_pool.create(std::u16string(1000, u'a'));
        const auto s_a = oom_pool.create(u"a");
        const auto s_big = oom_pool.create(std::u16string(2200000, u'b'));
        uint64_t b = 5000000;
        TraceStats stats;
        bool caught = false;
        try {
            rep_str.execute(s_many, s_a, s_big, 0, 0, oom_pool, chars, b, 32, stats.make(), {});
        } catch (const LinkedStringEdit::Failure& err) {
            check(err.status == 6 && std::string_view(err.reason) == "System.OutOfMemoryException" &&
                  err.message != 0 && !oom_pool.text(err.message).empty() &&
                  stats.throws == 1 && stats.cur_depth == 0, "wrong StringTooLong OOM fault");
            caught = true;
        }
        check(caught, "missing OutOfMemoryException_StringTooLong");
    }

    // StringPool capacity exhaustion during String.Insert leaves existing strings intact.
    {
        StringPool tight;
        const auto chunk = tight.create(std::u16string(1024 * 1024, u'z'));
        for (int i = 0; i < 6; ++i) (void)tight.create(std::u16string(1024 * 1024, u'y'));
        uint64_t b = 5000000;
        bool caught = false;
        try {
            insert.execute(chunk, 0, chunk, 0, 0, tight, chars, b, 32, {}, {});
        } catch (const ir::Error& err) {
            check(err.status == 7 && err.image == &insert.image(), "wrong StringPool exhaustion error");
            caught = true;
        }
        check(caught && tight.text(chunk).size() == 1024 * 1024, "StringPool exhaustion corrupted pool");
    }
    std::cout << "direct-null, OOM StringTooLong, and StringPool exhaustion verified\n";
}

}  // namespace

int main(int argc, char** argv) try {
    check(argc == 2, "expected System.Private.CoreLib.dll path");
    std::ifstream stream(argv[1], std::ios::binary);
    check(stream.good(), "missing CoreLib file");
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(stream), {}};
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    const Module core(image);

    const LinkedStringEdit copy_to(core, 0x060009B7u);
    const LinkedStringEdit insert(core, 0x06000A09u);
    const LinkedStringEdit rep_char(core, 0x06000A25u);
    const LinkedStringEdit rep_str(core, 0x06000A26u);
    for (const auto* plan : {&copy_to, &insert, &rep_char, &rep_str}) {
        check(plan->bytes() > plan->target().il_size && &plan->image() == &image,
              "incomplete CoreLib closure");
    }

    probe_copy_to(copy_to);
    probe_insert(insert);
    probe_replace_char(rep_char);
    probe_replace_string(rep_str);
    probe_null_and_oom(copy_to, insert, rep_char, rep_str);
    return 0;
} catch (const metadata::ParseError& error) {
    std::cerr << error.status << " " << error.reason << '\n';
    return 1;
} catch (const ir::Error& error) {
    std::cerr << error.status << " " << error.reason << '\n';
    return 1;
} catch (const StorageError& error) {
    std::cerr << error.status << " " << error.reason << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
