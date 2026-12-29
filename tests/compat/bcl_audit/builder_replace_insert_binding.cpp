#include "vm/typed/builder.h"
#include "vm/typed/linked_builder_append.h"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
using namespace novaclr;
using namespace novaclr::vm::typed;

void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

struct Observations {
    uint32_t depth = 0;
    uint32_t entries = 0;
};

struct Snapshot {
    std::u16string text;
    std::vector<Builders::ChunkLayout> layouts;
};

Snapshot capture(const Builders& storage, uint32_t receiver) {
    Snapshot s;
    s.text = std::u16string(storage.contents(receiver));
    const auto n = storage.chunk_count(receiver);
    s.layouts.reserve(n);
    for (uint32_t i = 1; i <= n; ++i) s.layouts.push_back(storage.chunk_layout(receiver, i));
    return s;
}

void assert_same(const Builders& storage, uint32_t receiver, const Snapshot& before, const char* why) {
    const auto now = capture(storage, receiver);
    check(now.text == before.text && now.layouts.size() == before.layouts.size(), why);
    for (size_t i = 0; i < before.layouts.size(); ++i) {
        check(now.layouts[i].offset == before.layouts[i].offset &&
              now.layouts[i].length == before.layouts[i].length &&
              now.layouts[i].capacity == before.layouts[i].capacity &&
              now.layouts[i].maximum == before.layouts[i].maximum, why);
    }
}

void sweep_replace(const LinkedBuilderAppend& replace_range) {
    Builders storage;
    StringPool strings;
    const auto receiver = storage.temporary();
    storage.append_text(receiver, u"aba");
    storage.append_text(receiver, u"bab");
    storage.append_text(receiver, u"aba");
    const auto before = capture(storage, receiver);

    Builders probe;
    const auto p = probe.temporary();
    probe.append_text(p, u"aba");
    probe.append_text(p, u"bab");
    probe.append_text(p, u"aba");
    Observations obs;
    interp::Options opt;
    opt.user = &obs;
    opt.on_enter = [](void* ctx, const Method&, uint32_t depth) noexcept {
        auto& seen = *static_cast<Observations*>(ctx);
        seen.depth = std::max(seen.depth, depth);
        ++seen.entries;
    };
    const auto good = replace_range.execute(probe, strings, p, u'a', opt, nullptr, u'Z', 1, {}, 7).result;
    check(!good.status && good.steps > 10 && obs.depth >= 5 && probe.contents(p) == u"abZbZbZba",
          "replace probe failed");

    // Test budget cuts across start, middle, and final steps.
    std::vector<uint64_t> cuts = {0, 1, 2, good.steps / 4, good.steps / 2, good.steps - 2, good.steps - 1};
    for (const auto b : cuts) {
        interp::Options lim;
        lim.budget = b;
        const auto fail = replace_range.execute(storage, strings, receiver, u'a', lim, nullptr, u'Z', 1, {}, 7).result;
        check(fail.status == 7 && fail.steps == b && fail.image == &replace_range.image() && fail.method,
              "wrong replace budget failure");
        assert_same(storage, receiver, before, "partial replace mutation leaked");
    }
    for (uint32_t d = 0; d < obs.depth; ++d) {
        interp::Options lim;
        lim.max_depth = d;
        const auto fail = replace_range.execute(storage, strings, receiver, u'a', lim, nullptr, u'Z', 1, {}, 7).result;
        check(fail.status == 7 && fail.image == &replace_range.image() && fail.method,
              "wrong replace depth failure");
        assert_same(storage, receiver, before, "replace depth cut leaked state");
    }
    interp::Options exact;
    exact.budget = good.steps;
    exact.max_depth = obs.depth;
    const auto ok = replace_range.execute(storage, strings, receiver, u'a', exact, nullptr, u'Z', 1, {}, 7).result;
    check(!ok.status && ok.steps == good.steps && storage.contents(receiver) == u"abZbZbZba",
          "replace recovery failed");
    std::cout << "replace steps=" << good.steps << " depth=" << obs.depth << " entries=" << obs.entries << '\n';
}

void sweep_insert(const LinkedBuilderAppend& insert_char, const LinkedBuilderAppend& insert_repeat) {
    Builders storage;
    StringPool strings;
    const auto receiver = storage.temporary();
    storage.append_text(receiver, u"ab");
    // Full 2-char chunk -> Insert(0, 'X') triggers MakeRoom split (16-char new chunk).
    const auto before = capture(storage, receiver);

    Builders probe;
    const auto p = probe.temporary();
    probe.append_text(p, u"ab");
    Observations obs;
    interp::Options opt;
    opt.user = &obs;
    opt.on_enter = [](void* ctx, const Method&, uint32_t depth) noexcept {
        auto& seen = *static_cast<Observations*>(ctx);
        seen.depth = std::max(seen.depth, depth);
        ++seen.entries;
    };
    const auto good = insert_char.execute(probe, strings, p, 0, opt, nullptr, u'X').result;
    check(!good.status && good.steps > 10 && obs.depth >= 4 && probe.contents(p) == u"Xab",
          "insert split probe failed");
    check(probe.chunk_count(p) == 3 && probe.chunk_layout(p, 2).capacity == 16 &&
          probe.chunk_layout(p, 2).length == 1, "expected 16-char split chunk");

    for (uint64_t b = 0; b < good.steps; ++b) {
        interp::Options lim;
        lim.budget = b;
        const auto fail = insert_char.execute(storage, strings, receiver, 0, lim, nullptr, u'X').result;
        check(fail.status == 7 && fail.steps == b && fail.image == &insert_char.image() && fail.method,
              "wrong insert budget cut");
        assert_same(storage, receiver, before, "partial insert split leaked");
    }
    for (uint32_t d = 0; d < obs.depth; ++d) {
        interp::Options lim;
        lim.max_depth = d;
        const auto fail = insert_char.execute(storage, strings, receiver, 0, lim, nullptr, u'X').result;
        check(fail.status == 7 && fail.image == &insert_char.image() && fail.method,
              "wrong insert depth cut");
        assert_same(storage, receiver, before, "insert depth cut leaked");
    }
    interp::Options exact;
    exact.budget = good.steps;
    exact.max_depth = obs.depth;
    const auto ok = insert_char.execute(storage, strings, receiver, 0, exact, nullptr, u'X').result;
    check(!ok.status && storage.contents(receiver) == u"Xab", "insert split recovery failed");

    // Second Insert(0, 'Y') must shift in-place inside the 16-char chunk (no new chunk allocated).
    const auto chunks_before_shift = storage.chunk_count(receiver);
    const auto shift = insert_char.execute(storage, strings, receiver, 0, {}, nullptr, u'Y').result;
    check(!shift.status && storage.contents(receiver) == u"YXab" &&
          storage.chunk_count(receiver) == chunks_before_shift, "second insert should shift in-place");
    check(!insert_char.execute(probe, strings, p, 0, {}, nullptr, u'Y').result.status &&
          probe.contents(p) == u"YXab", "probe second insert failed");

    // Repeat insert spanning chunks.
    const auto text = strings.create(u"hi");
    const auto before_rep = capture(storage, receiver);
    const auto rep_probe = insert_repeat.execute(probe, strings, p, 1, {}, nullptr, text, 3).result;
    check(!rep_probe.status && probe.contents(p) == u"YhihihiXab", "repeat insert probe failed");
    interp::Options cut;
    cut.budget = rep_probe.steps - 1;
    const auto rep_cut = insert_repeat.execute(storage, strings, receiver, 1, cut, nullptr, text, 3).result;
    check(rep_cut.status == 7, "expected repeat insert cut");
    assert_same(storage, receiver, before_rep, "partial repeat insert leaked");
    const auto rep_ok = insert_repeat.execute(storage, strings, receiver, 1, {}, nullptr, text, 3).result;
    check(!rep_ok.status && storage.contents(receiver) == u"YhihihiXab", "repeat insert recovery failed");

    std::cout << "insert split-steps=" << good.steps << " depth=" << obs.depth
              << " repeat-steps=" << rep_probe.steps << '\n';
}

void sweep_append_more(const LinkedBuilderAppend& append_sb, const LinkedBuilderAppend& append_bool,
                       const LinkedBuilderAppend& append_mem) {
    Builders storage;
    StringPool strings;
    const auto dst = storage.temporary();
    storage.append_text(dst, u"ab");
    const auto src = storage.temporary();
    storage.append_text(src, u"12");
    storage.append_text(src, u"345");
    const auto before = capture(storage, dst);

    Builders probe;
    const auto pdst = probe.temporary();
    probe.append_text(pdst, u"ab");
    const auto psrc = probe.temporary();
    probe.append_text(psrc, u"12");
    probe.append_text(psrc, u"345");
    const auto good = append_sb.execute(probe, strings, pdst, psrc, {}, nullptr).result;
    check(!good.status && probe.contents(pdst) == u"ab12345", "append builder probe failed");

    interp::Options lim;
    lim.budget = good.steps - 1;
    const auto cut = append_sb.execute(storage, strings, dst, src, lim, nullptr).result;
    check(cut.status == 7 && cut.steps == lim.budget, "expected append builder cut");
    assert_same(storage, dst, before, "partial append builder leaked");
    const auto ok = append_sb.execute(storage, strings, dst, src, {}, nullptr).result;
    check(!ok.status && storage.contents(dst) == u"ab12345", "append builder recovery failed");

    // Self append.
    const auto self_ok = append_sb.execute(storage, strings, dst, dst, {}, nullptr).result;
    check(!self_ok.status && storage.contents(dst) == u"ab12345ab12345", "self append failed");

    // Append(bool).
    const auto bool_ok = append_bool.execute(storage, strings, dst, 1, {}, nullptr).result;
    check(!bool_ok.status && storage.contents(dst) == u"ab12345ab12345True", "append bool failed");

    // Append(ReadOnlyMemory<char>) string-backed slice.
    const auto str = strings.create(u"hello!");
    LinkedBuilderAppend::Bounds bounds{1, 3, 6, str, 0, true};
    const auto mem_ok = append_mem.execute(storage, strings, dst, 1, {}, nullptr, 0, 0,
                                           strings.text(str), 0, nullptr, &bounds).result;
    check(!mem_ok.status && storage.contents(dst) == u"ab12345ab12345Trueell", "append memory failed");

    std::cout << "append-more builder-steps=" << good.steps << " bool+mem=ok\n";
}

void direct_null_and_budget(const LinkedBuilderAppend& replace_char, const LinkedBuilderAppend& insert_char,
                            const LinkedBuilderAppend& append_bool) {
    Builders storage;
    StringPool strings;
    const auto r_null = replace_char.execute(storage, strings, 0, u'a', {}, nullptr, u'b').result;
    check(r_null.status == 6 && std::string_view(r_null.reason) == "System.NullReferenceException",
          "direct null Replace");
    const auto i_null = insert_char.execute(storage, strings, 0, 0, {}, nullptr, u'a').result;
    check(i_null.status == 6 && std::string_view(i_null.reason) == "System.NullReferenceException",
          "direct null Insert");
    const auto b_null = append_bool.execute(storage, strings, 0, 1, {}, nullptr).result;
    check(b_null.status == 6 && std::string_view(b_null.reason) == "System.NullReferenceException",
          "direct null Append(bool)");

    // Storage limit exhaustion during MakeRoom split.
    const auto full = storage.temporary();
    const std::u16string max_text(8u * 1024 * 1024, u'x');
    storage.append_text(full, max_text);
    const auto snap = capture(storage, full);
    const auto denied = insert_char.execute(storage, strings, full, 0, {}, nullptr, u'y').result;
    check(denied.status == 7 && denied.method && denied.method->type == "System.GC",
          "expected storage limit in MakeRoom allocation");
    assert_same(storage, full, snap, "exhausted insert leaked state");
    std::cout << "direct null and exhausted storage retained failure origins\n";
}
}  // namespace

int main(int argc, char** argv) try {
    check(argc == 2, "expected local CoreLib path");
    std::ifstream stream(argv[1], std::ios::binary);
    check(stream.good(), "missing CoreLib");
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(stream), {}};
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    const Module core(image);

    const LinkedBuilderAppend replace_char(core, image.methods.at(0x4845 - 1));
    const LinkedBuilderAppend replace_range(core, image.methods.at(0x4846 - 1));
    const LinkedBuilderAppend insert_char(core, image.methods.at(0x4821 - 1));
    const LinkedBuilderAppend insert_text(core, image.methods.at(0x481c - 1));
    const LinkedBuilderAppend insert_repeat(core, image.methods.at(0x47f6 - 1));
    const LinkedBuilderAppend insert_array(core, image.methods.at(0x4822 - 1));
    const LinkedBuilderAppend insert_part(core, image.methods.at(0x4823 - 1));
    const LinkedBuilderAppend insert_view(core, image.methods.at(0x482d - 1));
    const LinkedBuilderAppend append_bool(core, image.methods.at(0x47f9 - 1));
    const LinkedBuilderAppend append_mem(core, image.methods.at(0x480b - 1));
    const LinkedBuilderAppend append_sb(core, image.methods.at(0x47ef - 1));
    const LinkedBuilderAppend append_sb_slice(core, image.methods.at(0x47f0 - 1));

    check(replace_char.overwrites() && replace_range.overwrites(), "overwrites flag");
    check(insert_char.mutates_chunks() && insert_text.mutates_chunks() && insert_repeat.mutates_chunks() &&
          insert_array.mutates_chunks() && insert_part.mutates_chunks() && insert_view.mutates_chunks(),
          "mutates_chunks flag");
    check(append_mem.reads_memory() && !append_bool.reads_memory(), "reads_memory flag");
    check(append_sb.bytes() > 0 && append_sb_slice.bytes() > 0, "append builder closure bytes");

    sweep_replace(replace_range);
    sweep_insert(insert_char, insert_repeat);
    sweep_append_more(append_sb, append_bool, append_mem);
    direct_null_and_budget(replace_char, insert_char, append_bool);
    return 0;
} catch (const metadata::ParseError& error) {
    std::cerr << error.status << " " << error.reason << '\n';
    return 1;
} catch (const ir::Error& error) {
    std::cerr << error.status << " " << error.reason << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
