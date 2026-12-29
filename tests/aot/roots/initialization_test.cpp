#include "aot/bridge.h"
#include "vm/initialization/session.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;

void check(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr, "initialization_test.cpp:%d failed\n", line);
        std::exit(1);
    }
}

#define CHECK(expr) check((expr), __LINE__)

using vm::initialization::Session;

struct Run : aot::Plan {
    gc::Heap& heap;
    unsigned entries = 0;
    unsigned compiled = 0;
    unsigned edges = 0;

    Run(gc::Heap& memory, const metadata::Image& image, const ir::Program& program,
        const std::vector<uint32_t>& interpret)
        : Plan(image, program, aot::generated(), interpret), heap(memory) {
        on_aot = [](aot::Trace* trace, uint32_t token) noexcept {
            auto& run = *static_cast<Run*>(trace);
            CHECK(token == 0x06000000u + run.entries);
            run.compiled |= 1u << (run.entries - 1);
        };
    }

    interp::Options observed() {
        auto opts = options();
        opts.on_enter = [](void* user, const metadata::Method& method, uint32_t depth) noexcept {
            auto& run = *static_cast<Run*>(static_cast<aot::Trace*>(user));
            CHECK(++run.entries == depth && depth <= 2);
            CHECK(method.name == (depth == 1 ? "Route" : "Divide"));
            // No handle exists yet. Only the verified .cctor's live
            // evaluation slots can protect the unpublished array.
            CHECK(run.heap.frame_depth() == 2);
            CHECK(run.heap.collect() && run.heap.live_count() == 1);
        };
        opts.on_call = [](void* user, const metadata::Method& caller, const ir::Instruction& site,
                          const metadata::Method& callee) noexcept {
            auto& run = *static_cast<Run*>(static_cast<aot::Trace*>(user));
            CHECK(caller.name == "Route" && callee.name == "Divide");
            CHECK(site.immediate == callee.token && ++run.edges == 1);
        };
        return opts;
    }
};

const metadata::Method& find(const metadata::Image& image, const char* name) {
    const metadata::Method* reader = nullptr;
    CHECK(metadata::resolve_method(image, "Access", name, "i32()", reader) == 0);
    return *reader;
}

uint64_t test_access(const metadata::Image& image, bool fault, unsigned mask) {
    gc::Heap heap;
    heap.set_stress(true);
    uint64_t first_steps = 0;
    {
        Session session(image, find(image, fault ? "Fail" : "Read"), heap);
        CHECK(session.initializer().name == ".cctor");
        CHECK(session.initializer().type == (fault ? "Broken" : "Ready"));
        const auto& program = session.scalar();
        CHECK(program.functions.size() == 2);
        std::vector<uint32_t> interpret;
        for (unsigned i = 0; i < 2; ++i) {
            if (!(mask & (1u << i))) {
                interpret.push_back(program.functions[i].method->token);
            }
        }
        Run run(heap, image, program, interpret);
        CHECK(!session.attempts() && heap.live_count() == 0 && heap.frame_depth() == 0);
        for (int pass = 0; pass < 2; ++pass) {
            const auto result = session.read(run.observed());
            CHECK(run.compiled == mask && run.entries == 2 && run.edges == 1);
            CHECK(session.attempts() == 1 && heap.frame_depth() == 0);
            CHECK(heap.collect() && heap.live_count() == 1);
            if (fault) {
                CHECK(result.status == 6 && result.method == program.functions[1].method);
                CHECK(std::string_view(result.reason) == "System.TypeInitializationException");
                CHECK(session.cause().status == 6 && session.cause().method == result.method);
                CHECK(std::string_view(session.cause().reason) == "System.DivideByZeroException");
                CHECK(result.il_offset == session.cause().il_offset);
                CHECK(image.bytes.at(result.method->il_offset + result.il_offset) == 0x5b);
            } else {
                CHECK(result.status == 0 && result.value == 29 && !session.cause().status);
            }
            if (!pass) {
                first_steps = result.steps;
            } else {
                CHECK(result.steps == (fault ? 1u : 4u));
                CHECK(first_steps > result.steps);
            }
        }
    }
    CHECK(heap.collect() && heap.live_count() == 0 && heap.frame_depth() == 0);
    return first_steps;
}

void test_budget_unwinds_before_and_after_publication(const metadata::Image& image,
                                                     uint64_t success_steps) {
    for (uint64_t budget = 0; budget < success_steps; ++budget) {
        gc::Heap heap;
        heap.set_stress(true);
        {
            Session session(image, find(image, "Read"), heap);
            // Compiled Route enters interpreted Divide. Exhaustion after
            // stsfld but before ret must also discard the staged handle.
            Run run(heap, image, session.scalar(), {session.scalar().functions[1].method->token});
            auto opts = run.observed();
            opts.budget = budget;
            const auto result = session.read(opts);
            CHECK(result.status == 7 && result.steps == budget && result.method);
            CHECK(heap.frame_depth() == 0 && heap.collect());
            CHECK(heap.live_count() == (budget && !session.cause().status ? 1u : 0u));
            const auto again = session.read(run.observed());
            if (session.cause().status) {
                CHECK(again.status == 7 && again.steps == 1);
            } else {
                CHECK(again.status == 0 && again.value == 29);
            }
            CHECK(session.attempts() == 1);
        }
        CHECK(heap.frame_depth() == 0 && heap.collect() && heap.live_count() == 0);
    }
}

void test_reject_before_execution(metadata::Image image) {
    gc::Heap heap;
    const auto& reader = find(image, "Read");
    const auto field = reader.il_offset + 1;
    CHECK(image.bytes.at(reader.il_offset) == 0x7e);
    const auto original = image.bytes.at(field);
    image.bytes.at(field) = 0;
    try {
        Session rejected(image, reader, heap);
        CHECK(false);
    } catch (const ir::Error& error) {
        CHECK(error.status == 3 && error.token == reader.token && error.il_offset == 0);
    }
    CHECK(heap.live_count() == 0 && heap.frame_depth() == 0);

    image.bytes.at(field) = original;
    const auto& init = Session(image, reader, heap).initializer();
    CHECK(init.il_size >= 6);
    const auto store = init.il_offset + init.il_size - 6;
    CHECK(image.bytes.at(store) == 0x80);
    const auto other = find(image, "Fail").il_offset + 1;
    CHECK(image.bytes.at(other) != original);
    image.bytes.at(store + 1) = image.bytes.at(other);
    try {
        Session rejected(image, reader, heap);
        CHECK(false);
    } catch (const ir::Error& error) {
        CHECK(error.status == 5 && error.token == init.token);
        CHECK(error.il_offset == store - init.il_offset);
    }
    CHECK(!heap.stats().full && heap.live_count() == 0 && heap.frame_depth() == 0);
}

}  // namespace

int main(int argc, char** argv) try {
    CHECK(argc == 2);
    std::ifstream file(argv[1], std::ios::binary);
    CHECK(file.good());
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{file}, {});
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    test_reject_before_execution(image);
    for (const bool fault : {false, true}) {
        const auto reference = test_access(image, fault, 0);
        if (!fault) {
            test_budget_unwinds_before_and_after_publication(image, reference);
        }
        for (unsigned mask = 1; mask < 4; ++mask) {
            CHECK(test_access(image, fault, mask) == reference);
        }
        std::printf("NovaCLR .cctor: %s, 4 routes x 2 reads, 1 attempt, %llu steps, depth/live 0/0\n",
                    fault ? "TypeInitializationException/DivideByZeroException" : "Read=29",
                    static_cast<unsigned long long>(reference));
    }
    return 0;
} catch (const metadata::ParseError& error) {
    std::fprintf(stderr, "metadata at %zu: %s\n", error.offset, error.reason);
    return 1;
} catch (const ir::Error& error) {
    std::fprintf(stderr, "IR %08x IL_%04x: %s\n", error.token, error.il_offset, error.reason);
    return 1;
}
