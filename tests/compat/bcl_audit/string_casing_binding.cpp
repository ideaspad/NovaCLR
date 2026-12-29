#include "vm/typed/linked_resource.h"
#include "vm/typed/linked_string_casing.h"

#include <algorithm>
#include <array>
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
    uint32_t memmoves = 0;
    uint32_t seq_eqs = 0;
    uint32_t max_depth = 0;
    uint32_t cur_depth = 0;

    LinkedStringCasing::Trace make() {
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
            }
        };
    }
};

LinkedStringCasing::Resource make_resource(StringPool& pool) {
    return [&pool](const Module& mod, uint32_t key) {
        return pool.create(linked_resource(mod, pool.text(key)));
    };
}

void probe_case_atomicity(const LinkedStringCasing& plan, bool upper, const char* label) {
    check(plan.returns_string() && plan.is_instance() && plan.parameter_count() == 0,
          "unexpected casing root metadata");
    // Prefix "AB" stays unchanged for upper (or "ab" for lower), then ASCII, Latin-1,
    // Greek, Cyrillic, Turkish dotted/dotless I, and Deseret supplementary surrogate pair.
    const std::u16string input = upper
        ? u"ABc\u00e9\u03b1\u0431Ii\u0130\u0131\xd801\xdc28"
        : u"abC\u00c9\u0391\u0411Ii\u0130\u0131\xd801\xdc00";
    const std::u16string expected = upper
        ? u"ABC\u00c9\u0391\u0411II\u0130\u0131\xd801\xdc00"
        : u"abc\u00e9\u03b1\u0431ii\u0130\u0131\xd801\xdc28";

    StringPool probe_pool;
    const auto p_in = probe_pool.create(input);
    uint64_t budget = 1000000;
    TraceStats stats;
    const auto p_res = plan.execute({p_in, 0, 0, 0, 0, 0}, probe_pool, budget, 32,
                                    stats.make(), make_resource(probe_pool));
    const uint64_t used = 1000000 - budget;
    check(used > 50 && stats.enters > 0 && stats.enters == stats.returns &&
          stats.unwinds == 0 && stats.cur_depth == 0 && stats.memmoves == 1 &&
          probe_pool.text(p_res) == expected, label);

    StringPool pool;
    const auto s_in = pool.create(input);
    (void)pool.symbol(u"");
    const auto last_before = pool.symbol(u"str");
    const auto next_expected = last_before + 1;

    std::vector<uint64_t> cuts;
    for (uint64_t c = 0; c < std::min<uint64_t>(used, 48); ++c) cuts.push_back(c);
    cuts.push_back(used / 4);
    cuts.push_back(used / 2);
    cuts.push_back((used * 3) / 4);
    for (uint64_t c = used > 48 ? used - 48 : 0; c < used; ++c) cuts.push_back(c);
    for (const auto cut : cuts) {
        uint64_t b = cut;
        bool failed = false;
        try {
            plan.execute({s_in, 0, 0, 0, 0, 0}, pool, b, 32, {}, make_resource(pool));
        } catch (const ir::Error& err) {
            check(err.status == 7 && err.image == &plan.image(), "wrong casing budget error");
            failed = true;
        }
        check(failed, "casing did not fail on budget cut");
    }
    for (uint32_t d = 0; d <= stats.max_depth; ++d) {
        uint64_t b = 1000000;
        bool failed = false;
        try {
            plan.execute({s_in, 0, 0, 0, 0, 0}, pool, b, d, {}, make_resource(pool));
        } catch (const ir::Error& err) {
            check(err.status == 7 && err.image == &plan.image(), "wrong casing depth error");
            failed = true;
        }
        check(failed, "casing did not fail on depth cut");
    }
    uint64_t exact_b = used;
    const auto res = plan.execute({s_in, 0, 0, 0, 0, 0}, pool, exact_b, stats.max_depth + 1,
                                  {}, make_resource(pool));
    check(exact_b == 0 && res == next_expected && pool.text(res) == expected,
          "casing leaked StringPool ID or failed exact recovery");
    std::cout << label << " steps=" << used << " depth=" << (stats.max_depth + 1)
              << " memmoves=" << stats.memmoves << " atomicity=ok\n";
}

void probe_search_and_compare(const LinkedStringCasing& eq_stat, const LinkedStringCasing& cmp6,
                              const LinkedStringCasing& starts, const LinkedStringCasing& ends,
                              const LinkedStringCasing& idx_ch, const LinkedStringCasing& idx4,
                              const LinkedStringCasing& last4) {
    StringPool pool;
    const auto a = pool.create(u"alpha \u0391\u03b2\xd801\xdc00 omega");
    const auto b = pool.create(u"ALPHA \u03b1\u0392\xd801\xdc28 OMEGA");
    const auto needle = pool.create(u"\u03b1\u0392\xd801\xdc28");
    const auto pref = pool.create(u"alpha ");
    const auto suff = pool.create(u" omega");

    auto check_budget_and_depth = [&](const LinkedStringCasing& plan, const std::array<uint32_t, 6>& args,
                                      uint32_t expected, const char* name, bool want_seq_eq = false) {
        uint64_t budget = 1000000;
        TraceStats stats;
        const auto got = plan.execute(args, pool, budget, 32, stats.make(), make_resource(pool));
        const uint64_t used = 1000000 - budget;
        check(got == expected && used > 5 && stats.enters == stats.returns &&
              stats.unwinds == 0 && stats.cur_depth == 0 && (!want_seq_eq || stats.seq_eqs > 0), name);
        for (const auto cut : std::array<uint64_t, 4>{0, 1, used / 2, used - 1}) {
            uint64_t cb = cut;
            bool failed = false;
            try {
                plan.execute(args, pool, cb, 32, {}, make_resource(pool));
            } catch (const ir::Error& err) {
                check(err.status == 7 && err.image == &plan.image(), "wrong search/compare budget error");
                failed = true;
            }
            check(failed, "missing search/compare budget failure");
        }
        for (uint32_t d = 0; d <= stats.max_depth; ++d) {
            uint64_t cb = 1000000;
            bool failed = false;
            try {
                plan.execute(args, pool, cb, d, {}, make_resource(pool));
            } catch (const ir::Error& err) {
                check(err.status == 7 && err.image == &plan.image(), "wrong search/compare depth error");
                failed = true;
            }
            check(failed, "missing search/compare depth failure");
        }
        uint64_t exact_b = used;
        const auto rec = plan.execute(args, pool, exact_b, stats.max_depth + 1, {}, make_resource(pool));
        check(exact_b == 0 && rec == expected, "search/compare exact recovery failed");
        std::cout << name << " steps=" << used << " depth=" << (stats.max_depth + 1)
                  << " seq_eqs=" << stats.seq_eqs << " ok\n";
    };

    check_budget_and_depth(eq_stat, {a, b, 5, 0, 0, 0}, 1, "Equals(Fold)");
    check_budget_and_depth(cmp6, {a, 0, b, 0, 20, 5}, 0, "Compare6(Fold)");
    check_budget_and_depth(starts, {a, pref, 4, 0, 0, 0}, 1, "StartsWith(Ord)", true);
    check_budget_and_depth(ends, {a, suff, 4, 0, 0, 0}, 1, "EndsWith(Ord)", true);
    check_budget_and_depth(idx_ch, {a, 0x03b1u, 5, 0, 0, 0}, 6, "IndexOfChar(NonAsciiFold)");
    check_budget_and_depth(idx4, {a, needle, 0, 16, 5, 0}, 6, "IndexOf4(Fold)");
    check_budget_and_depth(last4, {a, needle, 15, 16, 5, 0}, 6, "LastIndexOf4(Fold)");
}

void probe_null_oom_and_culture(const LinkedStringCasing& to_upper, const LinkedStringCasing& to_lower,
                                const LinkedStringCasing& eq_inst, const LinkedStringCasing& starts,
                                const LinkedStringCasing& ends, const LinkedStringCasing& cmp3,
                                const LinkedStringCasing& idx2, const LinkedStringCasing& last2) {
    StringPool pool;
    const auto s1 = pool.create(u"Alpha");
    const auto s2 = pool.create(u"alpha");

    // Direct call on ToUpperInvariant/ToLowerInvariant with null receiver -> ArgumentNullException("str").
    for (const auto* plan : {&to_upper, &to_lower}) {
        uint64_t b = 100000;
        bool caught = false;
        try {
            plan->execute({0, 0, 0, 0, 0, 0}, pool, b, 32, {}, make_resource(pool));
        } catch (const LinkedStringCasing::Failure& f) {
            check(f.status == 6 && std::string_view(f.reason) == "System.ArgumentNullException" &&
                  f.parameter != 0 && pool.text(f.parameter) == u"str",
                  "wrong direct-null casing fault");
            caught = true;
        }
        check(caught, "missing direct-null casing fault");
    }

    // Direct call on Equals(null, null, Ordinal) returns 1.
    {
        uint64_t b = 100000;
        const auto res = eq_inst.execute({0, 0, 4, 0, 0, 0}, pool, b, 32, {}, make_resource(pool));
        check(res == 1, "direct-call null.Equals(null, Ordinal) failed");
    }

    // Direct call on StartsWith/EndsWith/IndexOf/LastIndexOf with null receiver -> NullReferenceException.
    for (const auto* plan : {&starts, &ends, &idx2, &last2}) {
        uint64_t b = 100000;
        bool caught = false;
        try {
            plan->execute({0, s1, 4, 0, 0, 0}, pool, b, 32, {}, make_resource(pool));
        } catch (const LinkedStringCasing::Failure& f) {
            check(f.status == 6 && std::string_view(f.reason) == "System.NullReferenceException",
                  "wrong direct-null search fault");
            caught = true;
        }
        check(caught, "missing direct-null search fault");
    }

    // Culture-aware StringComparison modes 0..3 cleanly refuse with status 5.
    for (uint32_t mode = 0; mode <= 3; ++mode) {
        uint64_t b = 100000;
        bool refused = false;
        try {
            cmp3.execute({s1, s2, mode, 0, 0, 0}, pool, b, 32, {}, make_resource(pool));
        } catch (const ir::Error& err) {
            check(err.status == 5 && err.image == &cmp3.image() &&
                  std::string_view(err.reason) == "only Ordinal and OrdinalIgnoreCase are supported",
                  "wrong culture refusal error");
            refused = true;
        }
        check(refused, "missing culture mode refusal");
    }

    // StringPool capacity exhaustion during ToUpperInvariant leaves pool intact.
    {
        StringPool tight;
        const auto chunk = tight.create(std::u16string(1024 * 1024, u'a'));
        for (int i = 0; i < 6; ++i) (void)tight.create(std::u16string(1024 * 1024, u'b'));
        uint64_t b = 5000000;
        bool caught = false;
        try {
            to_upper.execute({chunk, 0, 0, 0, 0, 0}, tight, b, 32, {}, make_resource(tight));
        } catch (const ir::Error& err) {
            check(err.status == 7 && err.image == &to_upper.image(), "wrong StringPool exhaustion status");
            caught = true;
        }
        check(caught && tight.text(chunk).size() == 1024 * 1024, "StringPool exhaustion corrupted pool");
    }
    std::cout << "direct-null, culture refusal (0..3), and StringPool exhaustion verified\n";
}

}  // namespace

int main(int argc, char** argv) try {
    check(argc == 2, "expected System.Private.CoreLib.dll path");
    std::ifstream stream(argv[1], std::ios::binary);
    check(stream.good(), "missing CoreLib file");
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(stream), {}};
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    const Module core(image);

    constexpr std::array<uint32_t, 17> roots{
        0x06000A49u, 0x06000A4Cu,
        0x06000986u, 0x06000988u,
        0x06000973u, 0x0600097Au,
        0x06000997u, 0x06000981u,
        0x06000A5Du, 0x06000A5Fu,
        0x06000A62u, 0x06000A6Bu, 0x06000A6Cu, 0x06000A6Du,
        0x06000A77u, 0x06000A78u, 0x06000A79u,
    };
    std::vector<LinkedStringCasing> plans;
    plans.reserve(roots.size());
    for (const auto tok : roots) {
        plans.emplace_back(core, tok);
        const auto& p = plans.back();
        check(p.bytes() > p.target().il_size && &p.image() == &image, "incomplete CoreLib closure");
    }
    std::cout << "bound all 17 CoreLib roots cleanly\n";

    probe_case_atomicity(plans[0], false, "ToLowerInvariant");
    probe_case_atomicity(plans[1], true, "ToUpperInvariant");
    probe_search_and_compare(plans[3], plans[5], plans[6], plans[7], plans[10], plans[13], plans[16]);
    probe_null_oom_and_culture(plans[1], plans[0], plans[2], plans[6], plans[7], plans[4], plans[11], plans[14]);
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
