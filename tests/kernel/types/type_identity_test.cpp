#include "loader/framework_input.h"
#include "types/assignability.h"
#include "types/type_identity.h"
#include "vm/managed_heap.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::types;
using Blob = std::vector<std::uint8_t>;

void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

Blob read(const char* name) {
    std::ifstream file(name, std::ios::binary);
    Blob bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    check(!bytes.empty() && bytes.size() < UINT32_MAX, name);
    return bytes;
}

Bytes view(const Blob& bytes) { return {bytes.data(), static_cast<std::uint32_t>(bytes.size())}; }

template<class F>
void rejects(F test, Error code) {
    try {
        test();
    } catch (const Failure& problem) {
        check(problem.code == code, "unexpected failure");
        return;
    }
    throw std::runtime_error("negative control unexpectedly succeeded");
}

struct Fixtures {
    const metadata::CliImage cases{view(read("Inputs.dll"))};
    const metadata::CliImage left{view(read("Left.dll"))};
    const metadata::CliImage right{view(read("Right.dll"))};
    const loader::FrameworkInput core{view(read("System.Private.CoreLib.dll")), "win-x64"};
    const loader::FrameworkInput runtime{view(read("System.Runtime.dll")), "win-x64"};
    const loader::FrameworkInput interop{view(read("System.Runtime.InteropServices.dll")), "win-x64"};
    const loader::FrameworkInput collections{view(read("System.Collections.dll")), "win-x64"};

    BindingScope directory(const metadata::CliImage& a, const metadata::CliImage& b) const {
        return BindingScope({&cases, &a, &b, &runtime.image(), &interop.image(), &core.image(), &collections.image()},
                            {&core, &runtime, &interop, &collections});
    }
};

void ordinary(const BindingScope& scope) {
    require_ordinary_equivalence_scope(scope);
    InstantiationTable table(scope);
    const auto& cases = scope.image(0);
    MethodId shape = 0;
    for (std::uint32_t i = 1; i <= cases.tables().rows(6); ++i) {
        const auto token = 0x06000000u | i;
        if (cases.method(token).name == "Shape") shape = table.entry({0, token});
    }
    check(shape != 0, "missing shape");
    validate_method_constraints(table, shape);
    const auto& types = table.method(shape).parameters;
    check(types.size() == 36, "wrong input arity");
    const auto a = table.type(types[0]).definition;
    const auto b = table.type(types[1]).definition;
    check(a.token == b.token && a.image != b.image, "expected colliding TypeDef tokens");
    LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    std::vector<gc::ObjectRef> mirrors;
    for (const auto id : types) {
        check(!has_type_equivalence(table, id), "ordinary type marked as interop");
        mirrors.push_back(heap.runtime_type(id));
    }
    // The table of materialized mirrors is the only root source here.
    heap.collect_from([](auto) {}, gc::CollectionPhase::Full);
    std::ifstream file("expected.txt");
    const auto mirror_type = table.core_type("RuntimeType");
    for (std::size_t i = 0; i < types.size(); ++i) {
        const auto lhs = heap.represented_type(mirrors[i]);
        check(lhs == types[i] && heap.type_id(mirrors[i]) == mirror_type, "wrong represented type");
        check(heap.runtime_type(lhs) == mirrors[i], "mirror changed across collection");
        for (std::size_t j = 0; j < types.size(); ++j) {
            std::size_t x = 0, y = 0;
            bool equal = false, equivalent = false;
            std::string assembly;
            check((file >> x >> y >> equal >> equivalent >> assembly) && x == i && y == j, "oracle row");
            const auto rhs = heap.represented_type(mirrors[j]);
            check((TypeIdentity(table, lhs) == TypeIdentity(table, rhs)) == equal, "identity mismatch");
            check((mirrors[i] == mirrors[j]) == equal, "mirror mismatch");
            check(are_types_equivalent(table, lhs, rhs) == equivalent, "equivalence mismatch");
            check(scope.image(heap.represented_image(mirrors[i])).assembly_name() == assembly, "assembly mismatch");
        }
    }
    std::string extra;
    check(!(file >> extra), "extra rows");
    check(can_cast(table, types[21], types[22]) && !are_types_equivalent(table, types[21], types[22]),
          "array cast compatibility escaped into identity");
    const auto closed = heap.allocate(types[4]);
    check(heap.type_id(closed) == types[4], "runtime object type");
    rejects([&] { heap.represented_type(closed); }, Error::StaleHandle);
    rejects([&] { heap.represented_type({}); }, Error::StaleHandle);
    rejects([&] { TypeIdentity(table, 0); }, Error::BadArgument);
    const auto byref = table.byref(types[29]);
    check(TypeIdentity(table, byref) != TypeIdentity(table, types[29]), "byref confused with value");
    rejects([&] { has_type_equivalence(table, byref); }, Error::Unsupported);
    rejects([&] { are_types_equivalent(table, byref, byref); }, Error::Unsupported);
    InstantiationTable other(scope);
    const auto other_shape = other.entry(table.method(shape).definition);
    const auto other_first = other.method(other_shape).parameters.at(0);
    check(other_first == types[0] && TypeIdentity(other, other_first) != TypeIdentity(table, types[0]),
          "same numeric id crossed table boundaries");
    vm::ManagedHeap another_heap(table, layouts);
    rejects([&] { another_heap.represented_type(mirrors.front()); }, Error::StaleHandle);
    std::printf("first=%u comparisons=%zu post-GC and cross-table checks passed\n",
                a.image, types.size() * types.size());
}

void interop(const Fixtures& fixtures, const char* file) {
    const metadata::CliImage image(view(read(file)));
    const auto scope = fixtures.directory(fixtures.left, image);
    check(image.equivalence_candidate() >> 24 == 12, "absent marker");
    try {
        require_ordinary_equivalence_scope(scope);
        throw std::runtime_error("interop incorrectly authorized");
    } catch (const Failure& problem) {
        check(problem.code == Error::Unsupported && problem.image_index == 2 &&
              problem.token == image.equivalence_candidate(), "wrong opt-in origin");
    }
    InstantiationTable table(scope);
    const auto first = table.bind_type_in(table.module_type(1), scope.find_type(1, "Shapes", "Point").token);
    const auto second = table.bind_type_in(table.module_type(2), scope.find_type(2, "Shapes", "Point").token);
    check(TypeIdentity(table, first) != TypeIdentity(table, second), "interop identity conflated");
    rejects([&] { has_type_equivalence(table, second); }, Error::Unsupported);
    rejects([&] { are_types_equivalent(table, first, second); }, Error::Unsupported);
    std::printf("%s interop proof withheld, identity intact\n", file);
}
}  // namespace

int main() {
    try {
        const Fixtures input;
        ordinary(input.directory(input.left, input.right));
        ordinary(input.directory(input.right, input.left));
        for (const auto file : {"InteropA.dll", "InteropB.dll", "PIA.dll", "Imported.dll"}) interop(input, file);
        const metadata::CliImage a(view(read("InteropA.dll")));
        const metadata::CliImage b(view(read("InteropB.dll")));
        const auto scope = input.directory(a, b);
        InstantiationTable table(scope);
        const auto lhs = table.bind_type_in(table.module_type(1), scope.find_type(1, "Shapes", "Point").token);
        const auto rhs = table.bind_type_in(table.module_type(2), scope.find_type(2, "Shapes", "Point").token);
        check(TypeIdentity(table, lhs) != TypeIdentity(table, rhs), "distinct COM types lost identity");
        rejects([&] { are_types_equivalent(table, lhs, rhs); }, Error::Unsupported);
        rejects([&] { input.directory(input.left, input.left); }, Error::ResolutionFailed);
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s token=%08x image=%u\n", failure.reason, failure.token, failure.image_index);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
