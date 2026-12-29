// Run with the NumericMatrixCases image and its .NET 10 CoreLib.
#include "vm/typed/array_bind.h"
#include "vm/typed/linked_value_array.h"
#include "vm/typed/storage.h"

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

uint32_t matrix(Storage& store, ArrayViews& views, Type type, int32_t lower, int32_t length) {
    Call ctor{};
    ctor.builtin = Builtin::ArrayExtension;
    ctor.id = static_cast<uint32_t>(ArrayOp::MatrixCtor);
    ctor.owner = type;
    const std::vector<Number> args{{Kind::I32, static_cast<uint32_t>(lower)}, {Kind::I32, 1},
                                   {Kind::I32, 12}, {Kind::I32, static_cast<uint32_t>(length)}};
    const auto result = views.invoke(store, ctor, {}, args);
    check(result.kind == Kind::SystemArray, "invalid matrix result");
    return static_cast<uint32_t>(result.bits);
}

struct Roots {
    Storage& store;
    uint32_t source, target;
    unsigned polls = 0;
    std::exception_ptr failure{};

    static void visit(void* context, const Method&, const ir::Instruction&, uint32_t) noexcept {
        auto& state = *static_cast<Roots*>(context);
        if (state.failure) return;
        try {
            state.store.collect({state.source, state.target});
            ++state.polls;
        } catch (...) {
            state.failure = std::current_exception();
        }
    }
};

void check_heap() {
    gc::Heap heap;
    const auto a = heap.allocate_i32_array(2);
    const auto refs = heap.allocate_ref_array(1);
    const auto single = heap.allocate_primitive_array(gc::PrimitiveElement::Single, 2);
    uint8_t sentinel = 0;
    auto* out = &sentinel;
    check(!heap.borrow_i32_bytes(a, 7, 2, out) && !heap.borrow_i32_bytes(a, SIZE_MAX, 1, out) &&
          !heap.borrow_i32_bytes(a, 1, SIZE_MAX, out) && !heap.borrow_i32_bytes(refs, 0, 1, out) &&
          !heap.borrow_i32_bytes(single, 0, 4, out) && out == &sentinel, "invalid byte range published");
    check(heap.borrow_i32_bytes(a, 8, 0, out), "one-past empty view");
    check(heap.borrow_i32_bytes(a, 4, 4, out), "valid word");
    out[1] = 0x81;
    out = &sentinel;
    int32_t observed = 0;
    check(heap.read_i32(a, 4, observed) && observed == 0x8100, "byte projection mismatch");
    check(heap.collect() && !heap.borrow_i32_bytes(a, 0, 1, out) && out == &sentinel, "stale bytes published");
}

void exercise(const Module& local, const Module& core) {
    check_heap();
    Plan plan;
    plan.image = &local.image;
    plan.classes = local.classes;
    Storage store(plan);
    ArrayViews views;
    const Type type{Kind::SystemArray, 2};
    const Type wide{Kind::SystemArray, 0x102};
    const auto src = matrix(store, views, type, -3, 16);
    const auto dst = matrix(store, views, type, 8, 16);
    const auto longer = matrix(store, views, wide, 8, 16);
    Roots roots{store, views.matrix_root(src), views.matrix_root(dst)};
    store.set_element(roots.source, 0, 37);
    store.set_element(roots.source, 15, -81);
    store.set_element(roots.target, 0, 55);
    const auto& method = entry(core.image, "Copy", 5);
    const LinkedValueArray copy(core, method);
    check(!copy.accepts_matrix(store, views, src, -3, longer, 8, 1), "mixed-width copy admitted");
    check(!copy.accepts_matrix(store, views, src, -3, 0, 8, 1), "null descriptor admitted");
    uint8_t marker = 0;
    auto* raw = &marker;
    check(!views.borrow_matrix_bytes(store, longer, 127, 2, raw) && raw == &marker,
          "wide byte range overflow");
    interp::Options limits;
    limits.budget = 1;
    const auto low = copy.run_matrix(store, views, src, -3, dst, 8, 16, limits, nullptr);
    check(low.status == 7 && low.image == &core.image && low.method == &method && low.steps == 1 &&
          store.element(roots.target, 0) == 55, "budget did not preserve the destination");
    limits = {};
    limits.max_depth = 1;
    const auto shallow = copy.run_matrix(store, views, src, -3, dst, 8, 16, limits, nullptr);
    check(shallow.status == 7 && shallow.image == &core.image && store.element(roots.target, 0) == 55,
          "depth did not preserve the destination");
    const std::u16string* message = nullptr;
    LinkedValueArray::MatrixError error;
    const auto bad = copy.run_matrix(store, views, src, -3, dst, 9, 16, {}, nullptr, &message, &error);
    check(bad.status == 6 && bad.image == &core.image && bad.method && bad.method->name == "CopyImpl" &&
          bad.il_offset == 0xc1 && message && !message->empty() && error.parameter &&
          *error.parameter == u"destinationArray" && error.hresult == 0x80070057 &&
          store.element(roots.target, 0) == 55, "missing destination exception");
    interp::Options options;
    options.user = &roots;
    options.on_safepoint = Roots::visit;
    const auto guard = [&](int32_t first, int32_t last, int32_t length, const char16_t* name,
                           int32_t actual, const char16_t* reason) {
        check(copy.accepts_matrix(store, views, src, first, dst, last, length), "guard rejected before IL");
        const auto before = roots.polls;
        const auto failure = copy.run_matrix(store, views, src, first, dst, last, length,
                                             options, nullptr, &message, &error);
        if (roots.failure) std::rethrow_exception(roots.failure);
        check(failure.status == 6 && failure.image == &core.image && failure.method &&
              failure.method->type == "System.ArgumentOutOfRangeException" &&
              failure.method->name == (length < 0 ? "ThrowNegative" : "ThrowLess") &&
              failure.il_offset == (length < 0 ? 0x1du : 0x23u) && error.parameter && *error.parameter == name &&
              message && *message == reason && error.hresult == 0x80131502 && error.xcode &&
              store.boxed(error.actual) && store.unbox(error.actual) == actual && roots.polls > before &&
              store.element(roots.target, 0) == 55, "incorrect matrix range exception");
        const auto box = error.actual;
        store.collect({roots.source, roots.target});
        check(!store.alive(box), "escaped temporary guard root");

        auto limited = options;
        limited.budget = failure.steps - 1;
        const auto stopped = copy.run_matrix(store, views, src, first, dst, last, length,
                                             limited, nullptr, &message, &error);
        if (roots.failure) std::rethrow_exception(roots.failure);
        check(stopped.status == 7 && stopped.image == &core.image && stopped.method == failure.method &&
              stopped.il_offset == failure.il_offset && stopped.steps == limited.budget && !message &&
              !error.actual && !error.parameter && store.element(roots.target, 0) == 55,
              "interrupted guard published a partial exception or modified the destination");
    };
    guard(-4, -9, -3, u"length", -3, u"length ('-3') must be a non-negative value.");
    guard(-4, -9, 0, u"sourceIndex", -4, u"sourceIndex ('-4') must be greater than or equal to '-3'.");
    guard(-3, 7, 0, u"destinationIndex", 7, u"destinationIndex ('7') must be greater than or equal to '8'.");
    const auto result = copy.run_matrix(store, views, src, -3, dst, 8, 16, options, nullptr);
    if (roots.failure) std::rethrow_exception(roots.failure);
    check(!result.status && roots.polls > 0 && store.element(roots.target, 0) == 37 &&
          store.element(roots.target, 15) == -81, "copy after GC or fault failed");
    auto detached = method;
    try {
        LinkedValueArray invalid(core, detached);
        check(false, "detached definition accepted");
    } catch (const metadata::ParseError& invalid) {
        check(invalid.status == 5, "wrong detached definition status");
    }
    std::cout << "PASS numeric matrix byte ranges, identity, budget, exception, guards, recovery, GC polls "
              << roots.polls << '\n';
}
}  // namespace

int main(int argc, char** argv) try {
    check(argc == 3, "expected the numeric matrix fixture and CoreLib");
    const auto local = load(argv[1]), core = load(argv[2]);
    exercise(Module(local), Module(core));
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
