#include "vm/typed/builder.h"
#include "vm/typed/linked_builder_append.h"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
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
    uint32_t workers = 0;
    uint32_t qcalls = 0;
};

void limits(const LinkedBuilderAppend& plan, uint32_t length, bool large) {
    Builders storage;
    StringPool strings;
    const auto receiver = storage.temporary();
    const std::u16string initial(length, u'a');
    storage.append_text(receiver, initial);
    const auto count = storage.chunk_count(receiver);
    const auto before = storage.chunk_layout(receiver, count);
    check(before.length == length && before.capacity == length, "expected a full test chunk");
    const auto unchanged = [&] {
        const auto chunk = storage.chunk_layout(receiver, count);
        check(storage.chunk_count(receiver) == count && storage.chunk(receiver, count) == initial &&
              chunk.capacity == before.capacity && chunk.offset == before.offset && chunk.maximum == before.maximum,
              "partially published failed append");
    };

    Builders sample;
    const auto id = sample.temporary();
    sample.append_text(id, initial);
    Observations observed;
    interp::Options options;
    options.user = &observed;
    options.on_enter = [](void* context, const Method& m, uint32_t depth) noexcept {
        auto& seen = *static_cast<Observations*>(context);
        seen.depth = std::max(seen.depth, depth);
        ++seen.entries;
        if (m.type == "System.GC" && m.name.find("AllocateNewArrayWorker") != std::string::npos) ++seen.workers;
    };
    options.on_call = [](void* context, const Method&, const ir::Instruction&, const Method& target) noexcept {
        if (target.type == "System.GC" && target.name == "AllocateNewArray")
            ++static_cast<Observations*>(context)->qcalls;
    };
    const auto good = plan.execute(sample, strings, id, u'\0', options, nullptr).result;
    check(!good.status && good.steps && observed.depth > 1 && observed.entries > 1 &&
          observed.workers == static_cast<unsigned>(large) && observed.qcalls == static_cast<unsigned>(large),
          "missing actual allocation entry");
    for (uint64_t i = 0; i < good.steps; ++i) {
        interp::Options limited;
        limited.budget = i;
        const auto failed = plan.execute(storage, strings, receiver, u'\0', limited, nullptr).result;
        check(failed.status == 7 && failed.steps == i && failed.image == &plan.image() && failed.method &&
              failed.il_offset < failed.method->il_size, "wrong budget boundary");
        unchanged();
    }
    for (uint32_t i = 0; i < observed.depth; ++i) {
        interp::Options limited;
        limited.max_depth = i;
        const auto failed = plan.execute(storage, strings, receiver, u'\0', limited, nullptr).result;
        check(failed.status == 7 && failed.method && failed.image == &plan.image(), "wrong depth boundary");
        unchanged();
    }
    interp::Options exact;
    exact.budget = good.steps;
    exact.max_depth = observed.depth;
    const auto recovered = plan.execute(storage, strings, receiver, u'\0', exact, nullptr).result;
    check(!recovered.status && recovered.steps == good.steps && storage.chunk_count(receiver) == count + 1 &&
          storage.chunk(receiver, count) == initial && storage.chunk(receiver, count + 1) == std::u16string_view(u"\0", 1),
          "failed to recover a fresh call at the inclusive limits");
    std::cout << "length=" << length << " budget-cuts=" << good.steps << " depth-cuts=" << observed.depth
              << " entries=" << observed.entries << " worker=" << observed.workers
              << " qcall=" << observed.qcalls << '\n';
}

void text_cases(const Module& core, const LinkedBuilderAppend& character) {
    const LinkedBuilderAppend text(core, core.image.methods.at(0x47ed - 1));
    check(text.input() == Kind::String && character.input() == Kind::I32, "merged append overloads");
    Builders storage;
    StringPool strings;
    const auto receiver = storage.temporary();
    storage.append_text(receiver, u"abc");
    check(!character.execute(storage, strings, receiver, u'!', {}, nullptr).result.status, "initial chunk");
    const auto count = storage.chunk_count(receiver);
    const auto tail = storage.chunk_layout(receiver, count);
    check(tail.length == 1 && tail.capacity == 3, "expected two available units");
    const auto frozen = storage.to_string(receiver, strings);
    const auto src = strings.create(std::u16string_view(u"\0xYZ", 4));
    const auto unchanged = [&] {
        check(storage.chunk_count(receiver) == count && storage.chunk(receiver, count) == u"!" &&
              storage.chunk_layout(receiver, count).capacity == tail.capacity &&
              strings.text(frozen) == u"abc!" && strings.text(src) == std::u16string_view(u"\0xYZ", 4),
              "partial text copy became visible");
    };
    check(!text.execute(storage, strings, receiver, 0, {}, nullptr).result.status, "null argument");
    check(!text.execute(storage, strings, receiver, strings.create(u""), {}, nullptr).result.status, "empty argument");
    unchanged();
    // Deny the final ret after both CopyTo calls. Storage and the source
    // must be unchanged, even though the staged destination has been written.
    Builders probe;
    const auto trial = probe.temporary();
    probe.append_text(trial, u"abc");
    check(!character.execute(probe, strings, trial, u'!', {}, nullptr).result.status, "probe initial chunk");
    const auto success = text.execute(probe, strings, trial, src, {}, nullptr).result;
    check(!success.status && success.steps > 1, "expected successful two-part copy");
    interp::Options limited;
    limited.budget = success.steps - 1;
    LinkedBuilderAppend::Trace trace;
    const auto interrupted = text.execute(storage, strings, receiver, src, limited, &trace).result;
    check(interrupted.status == 7 && interrupted.steps == limited.budget && interrupted.method == &text.target() &&
          interrupted.il_offset == 0x16, "interrupted in the wrong append frame");
    size_t copied = 0;
    for (size_t i = 0; i < trace.used; ++i) {
        const auto& event = trace.at(i);
        if (event.callee->name == "CopyTo" && std::string_view(event.event) == "return") ++copied;
    }
    check(copied == 2, "expected both copies before the interruption");
    unchanged();
    limited.budget = success.steps;
    check(!text.execute(storage, strings, receiver, src, limited, nullptr).result.status, "fresh append after failure");
    check(storage.chunk_count(receiver) == count + 1 &&
          storage.chunk(receiver, count) == std::u16string_view(u"!\0x", 3) &&
          storage.chunk(receiver, count + 1) == u"YZ" && strings.text(frozen) == u"abc!" &&
          strings.text(src) == std::u16string_view(u"\0xYZ", 4), "invalid staged text publication");
    std::cout << "Append(String) copy-exits=" << copied << " cut=" << interrupted.steps
              << " recovered=" << success.steps << " persistent-snapshot=ok\n";
}

void faults(const LinkedBuilderAppend& plan) {
    Builders storage;
    StringPool strings;
    const auto null = plan.execute(storage, strings, 0, u'a', {}, nullptr).result;
    check(null.status == 6 && null.method == &plan.target() && null.il_offset == 1 &&
          std::string_view(null.reason) == "System.NullReferenceException", "direct-call null field");
    const auto receiver = storage.temporary();
    const std::u16string full(8u * 1024 * 1024, u'x');
    storage.append_text(receiver, full);
    const auto count = storage.chunk_count(receiver);
    const auto denied = plan.execute(storage, strings, receiver, u'y', {}, nullptr).result;
    check(denied.status == 7 && denied.method && denied.method->type == "System.GC" &&
          storage.chunk_count(receiver) == count && storage.chunk(receiver, count) == full, "storage limit leaked state");
    std::cout << "direct null and exhausted storage retained their failure origin\n";
}
}  // namespace

int main(int argc, char** argv) try {
    const bool only_text = argc == 3 && std::string_view(argv[2]) == "--text";
    check(argc == 2 || only_text, "expected local CoreLib path and optional --text");
    std::ifstream stream(argv[1], std::ios::binary);
    check(stream.good(), "missing implementation");
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(stream), {}};
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    const Module core(image);
    // Physical token of the 10.0.14 reference package used by the differential host.
    const auto& target = image.methods.at(0x47fa - 1);
    const LinkedBuilderAppend plan(core, target);
    check(plan.bytes() > target.il_size && &plan.image() == &image, "missing allocation closure");
    text_cases(core, plan);
    if (only_text) return 0;
    limits(plan, 1023, false);
    limits(plan, 1024, true);
    faults(plan);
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
