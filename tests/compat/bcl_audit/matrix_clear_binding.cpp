// Run with MatrixClearCases and its x64 .NET 10 CoreLib.
#include "vm/typed/array_bind.h"
#include "vm/typed/linked_value_array.h"
#include "vm/typed/values.h"

#include <array>
#include <exception>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::vm::typed;

void check(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

Image load(const char* path) {
    std::ifstream file(path, std::ios::binary);
    check(file.good(), "missing assembly");
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
    return metadata::parse_image(bytes.data(), bytes.size());
}

struct Roots {
    ValuePool& pool;
    Storage& storage;
    uint32_t owner;
    unsigned polls = 0;
    std::exception_ptr error{};

    void collect() {
        std::vector<gc::Ref> roots;
        std::set<uint32_t> delegates;
        pool.append_roots(owner, roots, delegates);
        check(delegates.empty(), "unexpected delegate");
        storage.collect(std::move(roots));
    }

    static void visit(void* context, const Method&, const ir::Instruction&, uint32_t) noexcept {
        auto& roots = *static_cast<Roots*>(context);
        if (roots.error) return;
        try {
            roots.collect();
            ++roots.polls;
        } catch (...) {
            roots.error = std::current_exception();
        }
    }
};

void exercise(const Module& local, const Module& core) {
    uint32_t type = 0;
    for (uint32_t i = 1; i <= local.tables.count(2); ++i) {
        if (local.tables.string(local.tables.get(2, i, 1)) == "Links") type = 0x02000000u | i;
    }
    check(type, "missing Links fixture");
    const auto layout = ValueLayout::load(local.image, type);
    const auto& shape = layout.descriptor();
    check(shape.size_bytes == 16 && shape.fields.size() == 2 && shape.reference_offsets.size() == 2,
          "wrong matrix element layout");
    Plan plan;
    plan.image = &local.image;
    plan.classes = local.classes;
    for (const auto& field : shape.fields) plan.fields[field.token] = {{Kind::Array}, type};
    ValuePool pool(plan);
    Storage storage(plan);
    StructMatrices matrices;
    Call ctor{};
    ctor.builtin = Builtin::ArrayExtension;
    ctor.id = static_cast<uint32_t>(ArrayOp::MatrixCtor);
    ctor.owner = struct_matrix_type(type, 2);
    const std::vector<Number> args{{Kind::I32, static_cast<uint32_t>(-9)}, {Kind::I32, 4},
                                   {Kind::I32, 12}, {Kind::I32, 3}};
    const auto id = static_cast<uint32_t>(matrices.invoke(pool, ctor, 0, args).bits);
    const LinkedValueArray range(core, core.image.methods.at(0x287 - 1));
    const LinkedValueArray whole(core, core.image.methods.at(0x286 - 1));
    const LinkedValueArray copy(core, core.image.methods.at(0x27e - 1));
    check(range.accepts_clear(pool, matrices, id) && whole.accepts_clear(pool, matrices, id) &&
          !range.accepts_clear(pool, matrices, pool.new_array(type, 12)) &&
          !range.accepts_clear(pool, matrices, 0) && !copy.accepts_clear(pool, matrices, id),
          "incorrect matrix clear admission");

    Roots roots{pool, storage, id};
    std::array<uint32_t, 24> values{};
    for (uint32_t i = 0; i < values.size(); ++i) {
        values[i] = storage.array(1);
        pool.write_ref(pool.element_address(id, i / 2), shape.fields.at(i % 2).token, {values[i], Kind::Array});
    }
    const auto verify = [&](uint32_t first, uint32_t count) {
        if (roots.error) std::rethrow_exception(roots.error);
        roots.collect();
        for (uint32_t i = 0; i < values.size(); ++i) {
            const auto cell = pool.element_address(id, i / 2);
            const bool live = i / 2 < first || i / 2 >= first + count;
            check(storage.alive(values[i]) == live &&
                  pool.read_ref(cell, shape.fields.at(i % 2).token).bits == (live ? values[i] : 0),
                  "wrong reference retained after matrix clear");
        }
    };
    verify(0, 0);
    interp::Options options;
    options.user = &roots;
    options.on_safepoint = Roots::visit;
    LinkedValueArray::MatrixError details;
    const std::u16string* message = nullptr;
    const auto clear = [&](int32_t index, int32_t count, const interp::Options& limits) {
        return range.clear_matrix(storage, pool, matrices, id, index, count, limits, nullptr, &message, &details);
    };
    const auto reject = [&](int32_t index, int32_t count) {
        const auto result = clear(index, count, options);
        check(result.status == 6 && result.image == &core.image &&
              result.method == &core.image.methods.at(0x2449 - 1) && result.il_offset == 5 &&
              message && !message->empty() && details.hresult == 0x80131508 &&
              details.xcode == 0xe0434352 && !details.actual && !details.parameter,
              "wrong matrix clear exception or original location");
        verify(0, 0);
        auto limited = options;
        limited.budget = result.steps - 1;
        const auto stopped = clear(index, count, limited);
        check(stopped.status == 7 && stopped.steps == limited.budget && stopped.image == &core.image &&
              stopped.method == result.method && stopped.il_offset == 5 && !message && !details.hresult &&
              !details.xcode, "interrupted constructor leaked an exception");
        verify(0, 0);
    };
    reject(-10, 0);
    reject(-9, -1);
    reject(-8, 12);
    reject(INT32_MAX, 1);
    auto shallow = options;
    shallow.max_depth = 2;
    const auto depth = clear(-10, 0, shallow);
    check(depth.status == 7 && depth.image == &core.image && depth.method == &core.image.methods.at(0x2449 - 1) &&
          depth.il_offset == 0 && !message && !details.hresult, "wrong constructor depth failure");
    verify(0, 0);
    check(!clear(3, 0, options).status && !message, "legal one-past empty range failed");
    verify(0, 0);
    check(!clear(-8, 10, options).status && !message && roots.polls, "cross-row clear failed");
    verify(1, 10);
    check(!whole.clear_matrix(storage, pool, matrices, id, 0, 12, options, nullptr).status,
          "whole matrix clear failed");
    verify(0, 12);
    std::cout << "PASS matrix clear, 24 reference slots, signed bounds, budget, recovery and GC polls "
              << roots.polls << '\n';
}
}  // namespace

int main(int argc, char** argv) try {
    check(argc == 3, "expected MatrixClearCases and CoreLib");
    const auto local = load(argv[1]), core = load(argv[2]);
    exercise(Module(local), Module(core));
    return 0;
} catch (const novaclr::metadata::ParseError& error) {
    std::cerr << error.status << " metadata " << error.reason << '\n';
    return 1;
} catch (const novaclr::vm::typed::StorageError& error) {
    std::cerr << error.status << " storage " << error.reason << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
