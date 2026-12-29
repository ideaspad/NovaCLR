// Run with ReferenceTransferCases and its .NET 10 CoreLib. Pass the
// StructMatrixShapeCases image as the third argument for bounded value arrays.
#include "vm/typed/array_bind.h"
#include "vm/typed/linked_value_array.h"
#include "vm/typed/storage.h"
#include "vm/typed/values.h"

#include <algorithm>
#include <exception>
#include <fstream>
#include <iostream>
#include <iterator>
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
    check(file.good(), "missing image");
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
    return metadata::parse_image(bytes.data(), bytes.size());
}

const Method& entry(const Image& image, const char* name, unsigned arity) {
    const auto match = [&](const Method& method) {
        return method.type == "System.Array" && method.name == name && method.parameter_count == arity &&
               (arity == 1 || image.bytes.at(method.signature_offset + method.signature_size - 1) == 8);
    };
    const auto method = std::find_if(image.methods.begin(), image.methods.end(), match);
    check(method != image.methods.end(), "missing transfer method");
    return *method;
}

uint32_t matrix(Storage& store, ArrayViews& views, uint32_t element, int32_t lower, int32_t length) {
    Call ctor{};
    ctor.builtin = Builtin::ArrayExtension;
    ctor.id = static_cast<uint32_t>(ArrayOp::MatrixCtor);
    ctor.owner = reference_matrix_type(element, 2);
    const std::vector<Number> args{{Kind::I32, static_cast<uint32_t>(lower)}, {Kind::I32, 1},
                                   {Kind::I32, 12}, {Kind::I32, static_cast<uint32_t>(length)}};
    const auto result = views.invoke(store, ctor, {}, args);
    check(result.kind == Kind::SystemArray, "invalid matrix result");
    return static_cast<uint32_t>(result.bits);
}

struct Roots {
    Storage& store;
    uint32_t source, target, first, last, old_first, old_last;
    int polls = 0;
    std::exception_ptr failure{};

    static void visit(void* context, const Method& method, const ir::Instruction& site, uint32_t depth) noexcept {
        auto& state = *static_cast<Roots*>(context);
        if (site.immediate != 0x06003eacu || state.failure) return;
        try {
            check(method.name == "BulkMoveWithWriteBarrierBatch" && depth == 4, "incorrect poll source");
            ++state.polls;
            auto& heap = state.store;
            heap.collect({state.source, state.target});
            check(heap.alive(state.first) && heap.alive(state.last), "source edge lost");
            check(!heap.alive(state.old_first) && heap.alive(state.old_last) == (state.polls == 1),
                  "wrong edges at batch boundary");
            const auto start = heap.object_element(state.target, 0);
            const auto tail = heap.object_element(state.target, 2048);
            check(start.kind == Kind::Object && start.bits == state.first, "first batch not visible");
            check(tail.kind == Kind::Object && tail.bits == (state.polls == 1 ? state.old_last : state.last),
                  "incorrect tail object");
        } catch (...) {
            state.failure = std::current_exception();
        }
    }
};

void dimensions(const Module& core, Storage& store, const ArrayViews& views, uint32_t id) {
    const auto& method = entry(core.image, "GetLongLength", 1);
    const LinkedValueArray length(core, method);
    const LinkedValueArray lower(core, entry(core.image, "GetLowerBound", 1));
    check(!length.accepts_matrix(store, views, id, -7, id, -7, 1), "query admitted as transfer");
    const std::u16string* message = nullptr;
    interp::Options options;
    options.budget = 1;
    const auto limited = length.dimension(store, views, id, 1, options, nullptr, message);
    check(limited.status == 7 && limited.steps == 1 && limited.image == &core.image &&
          limited.method == &method && limited.il_offset == 1, "invalid dimension budget origin");
    options = {};
    options.max_depth = 1;
    const auto shallow = length.dimension(store, views, id, 1, options, nullptr, message);
    check(shallow.status == 7 && shallow.image == &core.image && shallow.method == &method &&
          shallow.il_offset == 2, "invalid dimension depth origin");
    LinkedValueArray::MatrixError details;
    const auto failed = length.dimension(store, views, id, 2, {}, nullptr, message, &details);
    check(failed.status == 6 && failed.image == &core.image &&
          failed.method == &entry(core.image, "GetLength", 1) && failed.il_offset == 0x22 &&
          message && !message->empty() && details.hresult == 0x80131508 && details.xcode == 0xe0434352 &&
          !details.parameter && !details.actual, "missing nested dimension exception");
    options = {};
    options.budget = failed.steps - 1;
    const auto interrupted = length.dimension(store, views, id, 2, options, nullptr, message, &details);
    check(interrupted.status == 7 && interrupted.steps == options.budget && interrupted.image == &core.image &&
          interrupted.method == failed.method && interrupted.il_offset == failed.il_offset &&
          !message && !details.hresult && !details.xcode, "interrupted dimension published an exception");
    const auto valid = length.dimension(store, views, id, 1, {}, nullptr, message, &details);
    check(!valid.status && valid.value == 4 && !message, "failed dimension recovery");
    const auto first = lower.dimension(store, views, id, 0, {}, nullptr, message);
    check(!first.status && first.value == -7, "incorrect signed first lower bound");
    bool rejected = false;
    try {
        const Method detached = method;
        const LinkedValueArray other(core, detached);
        (void)other;
    } catch (const metadata::ParseError& error) {
        rejected = error.status == 5;
    }
    check(rejected, "detached dimension MethodDef accepted");
}

void value_dimensions(const Module& local, const Module& core) {
    uint32_t type = 0;
    for (uint32_t i = 1; i <= local.tables.count(2); ++i) {
        if (local.tables.string(local.tables.get(2, i, 1)) == "Pair") type = 0x02000000u | i;
    }
    check(type != 0, "missing value matrix element");
    Plan plan;
    plan.image = &local.image;
    plan.classes = local.classes;
    Storage store(plan);
    ValuePool pool(plan);
    StructMatrices matrices;
    Call ctor{};
    ctor.builtin = Builtin::ArrayExtension;
    ctor.id = static_cast<uint32_t>(ArrayOp::MatrixCtor);
    ctor.owner = struct_matrix_type(type, 2);
    const std::vector<Number> args{{Kind::I32, static_cast<uint32_t>(-7)}, {Kind::I32, 2},
                                   {Kind::I32, 12}, {Kind::I32, 4}};
    const auto id = static_cast<uint32_t>(matrices.invoke(pool, ctor, 0, args).bits);
    const auto clone = static_cast<uint32_t>(matrices.memberwise_clone(pool, id).bits);
    const LinkedValueArray length(core, entry(core.image, "GetLength", 1));
    const LinkedValueArray lower(core, entry(core.image, "GetLowerBound", 1));
    const LinkedValueArray upper(core, entry(core.image, "GetUpperBound", 1));
    const std::u16string* message = nullptr;
    for (auto owner : {id, clone}) {
        const auto first = lower.dimension(store, pool, matrices, owner, 0, {}, nullptr, message);
        const auto count = length.dimension(store, pool, matrices, owner, 1, {}, nullptr, message);
        const auto end = upper.dimension(store, pool, matrices, owner, 1, {}, nullptr, message);
        check(!first.status && !count.status && !end.status && first.value == -7 && count.value == 4 &&
              end.value == 15 && !message, "wrong value matrix bounds");
    }
    const auto vector = pool.new_array(type, 8);
    try {
        lower.dimension(store, pool, matrices, vector, 0, {}, nullptr, message);
        check(false, "value vector accepted as a matrix");
    } catch (const metadata::ParseError& error) {
        check(error.status == 5, "wrong value vector rejection");
    }
    try {
        matrices.matrix_header_word(id, 4);
        check(false, "invalid value matrix header offset accepted");
    } catch (const StorageError& error) {
        check(error.status == 3, "wrong header offset rejection");
    }
    std::cout << "PASS bounded value matrix, clone and vector separation\n";
}

void exercise(const Module& local, const Module& core) {
    Plan plan;
    plan.image = &local.image;
    plan.classes = local.classes;
    const auto ctor = std::find_if(local.image.methods.begin(), local.image.methods.end(), [](const Method& method) {
        return method.type == "MatrixBase" && method.name == ".ctor";
    });
    check(ctor != local.image.methods.end(), "missing local element");
    const auto element = local.owners.at(ctor->token);
    Storage store(plan);
    ArrayViews views;
    const auto id = matrix(store, views, element, -7, 4);
    dimensions(core, store, views, id);
    const auto data = views.matrix_root(id);
    const auto first = store.object(element);
    const auto last = store.object(element);
    store.set_object_element(data, 0, {first, Kind::Object});
    store.set_object_element(data, 3, {last, Kind::Object});
    const LinkedValueArray range(core, entry(core.image, "Clear", 3));
    const LinkedValueArray whole(core, entry(core.image, "Clear", 1));
    const auto bad = range.run_matrix(store, views, id, -8, id, -8, 1, {}, nullptr);
    check(bad.status == 6 && bad.method && bad.method->name == "ThrowIndexOutOfRangeException",
          "missing original range throw");
    store.collect({data});
    check(store.alive(first) && store.alive(last), "range error lost a GC edge");
    interp::Options limits;
    limits.budget = 1;
    const auto limited = range.run_matrix(store, views, id, -7, id, -7, 1, limits, nullptr);
    check(limited.status == 7 && store.object_element(data, 0).bits == first, "invalid budget recovery");
    check(!range.run_matrix(store, views, id, -7, id, -7, 1, {}, nullptr).status, "range clear failed");
    store.collect({data});
    check(!store.alive(first) && store.alive(last) && store.object_element(data, 0).kind == Kind::Null,
          "incorrect cleared edges");
    check(!whole.run_matrix(store, views, id, 0, id, 0, 4, {}, nullptr).status, "whole clear failed");
    store.collect({data});
    check(!store.alive(last), "stale trailing edge");
    constexpr int32_t count = 2049;
    const auto src = matrix(store, views, element, -7, count);
    const auto dst = matrix(store, views, element, 23, count);
    Roots roots{store, views.matrix_root(src), views.matrix_root(dst), store.object(element), store.object(element),
                store.object(element), store.object(element)};
    store.set_object_element(roots.source, 0, {roots.first, Kind::Object});
    store.set_object_element(roots.source, count - 1, {roots.last, Kind::Object});
    store.set_object_element(roots.target, 0, {roots.old_first, Kind::Object});
    store.set_object_element(roots.target, count - 1, {roots.old_last, Kind::Object});
    const LinkedValueArray copy(core, entry(core.image, "Copy", 5));
    check(copy.accepts_matrix(store, views, src, -7, dst, 23, count) &&
          !copy.accepts_matrix(store, views, src, -7, dst, 24, count), "bad copy admission");
    interp::Options options;
    options.user = &roots;
    options.on_safepoint = Roots::visit;
    const auto copied = copy.run_matrix(store, views, src, -7, dst, 23, count, options, nullptr);
    if (roots.failure) std::rethrow_exception(roots.failure);
    check(!copied.status && roots.polls == 2, "missing matrix bulk poll");
    for (const auto owner : {src, dst}) {
        check(!whole.run_matrix(store, views, owner, 0, owner, 0, count, {}, nullptr).status, "post-copy clear failed");
        store.collect({roots.source, roots.target});
        check(store.alive(roots.first) == (owner == src) && store.alive(roots.last) == (owner == src),
              "incorrect post-copy roots");
    }
    std::cout << "PASS matrix dimension identity, budget, depth, exception recovery and bounds, original range throw, budget recovery and two bulk GC polls\n";
}
}  // namespace

int main(int argc, char** argv) try {
    check(argc == 3 || argc == 4, "expected reference transfer fixture, CoreLib and optional value fixture");
    const auto local = load(argv[1]), core = load(argv[2]);
    exercise(Module(local), Module(core));
    if (argc == 4) {
        const auto values = load(argv[3]);
        value_dimensions(Module(values), Module(core));
    }
    return 0;
} catch (const novaclr::metadata::ParseError& e) {
    std::cerr << e.status << " metadata " << e.reason << '\n';
    return 1;
} catch (const novaclr::vm::typed::StorageError& e) {
    std::cerr << e.status << " storage " << e.reason << '\n';
    return 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
