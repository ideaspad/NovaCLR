#include "vm/generics/execute.h"

#include "metadata/tables.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <string>

namespace {

namespace meta = novaclr::metadata;
namespace gc = novaclr::gc;
using namespace novaclr::vm::generics;
using novaclr::vm::semantics::Sharing;

#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition); std::exit(1); \
} } while (false)

struct Target {
    uint32_t spec;
    uint32_t method;
};

using Targets = std::map<std::string, Target>;

Value number(int32_t n) { return {Type::I32, n, 0}; }
Value object(gc::Ref value) { return {Type::Object, 0, value}; }
Value array(gc::Ref value) { return {Type::I32Array, 0, value}; }

void test_instances(const meta::Image& image, const Targets& targets) {
    gc::Heap heap;
    Session vm(image, heap);
    const auto run = [&](const char* name, std::vector<Value> arguments, bool stress = false) {
        const Target target = targets.at(name);
        const Result result = vm.invoke(target.spec, arguments, 100, stress);
        if (result.status) {
            std::fprintf(stderr, "%s: status %d IL_%04X %s\n", name, result.status,
                         result.il_offset, result.reason);
        }
        CHECK(!result.status && result.instance && heap.frame_depth() == 0);
        CHECK(result.method_token == target.method && result.instance->definition.method == target.method);
        return result;
    };

    const auto spec = targets.at("Number").spec;
    CHECK(vm.invoke(0x2b000000, {}).status == 2);
    CHECK(vm.invoke(0x2bffffff, {}).status == 2);
    CHECK(vm.invoke(targets.at("Number").method, {number(5)}).status == 2);
    CHECK(vm.invoke(spec, {}).status == 2);
    CHECK(vm.invoke(spec, {object(0)}).status == 2);
    CHECK(vm.invoke(targets.at("Wide").spec, {number(1)}).status == 5);
    CHECK(vm.instance_count() == 0);

    const auto integer = run("Number", {number(-17)});
    CHECK(integer.value.scalar == -17 && integer.value.type == Type::I32 && integer.steps == 2);
    CHECK(integer.instance->sharing == Sharing::Dedicated && !integer.instance->dictionary);
    CHECK(run("Number", {number(51)}).instance == integer.instance && vm.instance_count() == 1);
    const auto exhausted = vm.invoke(spec, {number(7)}, 1);
    CHECK(exhausted.status == 7 && exhausted.steps == 1 && exhausted.il_offset == 1);
    CHECK(vm.invoke(spec, {number(7)}, 2).value.scalar == 7);

    const auto x = heap.allocate(8);
    const auto y = heap.allocate(8);
    const auto a = heap.allocate_i32_array(2);
    CHECK(x && y && a);
    CHECK(vm.invoke(targets.at("ArrayId").spec, {array(x)}).status == 2);
    CHECK(vm.instance_count() == 1 && heap.frame_depth() == 0);
    const auto ref = run("ObjectId", {object(x)});
    const auto items = run("ArrayId", {array(a)});
    CHECK(ref.value.reference == x && items.value.reference == a);
    CHECK(ref.instance->sharing == Sharing::Dictionary && ref.instance->dictionary != 0);
    CHECK(ref.instance->dictionary != items.instance->dictionary);
    CHECK(ref.instance->definition.method == integer.instance->definition.method);
    CHECK(ref.instance->definition.eh_and_roots != integer.instance->definition.eh_and_roots);
    CHECK(run("ClassOnly", {object(x)}).value.reference == x);
    CHECK(run("ObjectId", {object(0)}).value.reference == 0);
    const auto project = run("Project", {object(x), number(23)});
    const auto reverse = run("Reverse", {number(7), object(y)});
    CHECK(project.value.scalar == 23 && reverse.value.reference == y);
    CHECK(project.instance->dictionary != reverse.instance->dictionary);
    CHECK(project.instance->method_arguments[0] == reverse.instance->method_arguments[1]);
    CHECK(run("Same", {number(4), number(9)}).value.scalar == 9);
    CHECK(run("Left", {number(3), number(8)}).value.scalar == 3);
    CHECK(run("Right", {number(3), number(8)}).value.scalar == 8);
    CHECK(run("SelectInt", {number(0), number(4), number(7)}).value.scalar == 4);
    CHECK(run("SelectInt", {number(2), number(4), number(7)}).value.scalar == 7);
    CHECK(run("GenericInt", {number(1), number(-15)}).value.scalar == -15);
    const auto mixed = run("GenericRef", {number(3), object(x)});
    const auto reversed = run("GenericReversed", {object(x), number(21)});
    const auto both = run("GenericBoth", {object(x), object(y)});
    CHECK(mixed.value.reference == x && reversed.value.scalar == 21 && both.value.reference == y);
    CHECK(mixed.method_token == reversed.method_token && reversed.method_token == both.method_token);
    CHECK(mixed.instance->definition.type_arity == 1 && mixed.instance->definition.method_arity == 1);
    CHECK(mixed.instance->type_arguments == reversed.instance->method_arguments);
    CHECK(mixed.instance->method_arguments == reversed.instance->type_arguments);
    CHECK(mixed.instance->dictionary != reversed.instance->dictionary);
    CHECK(mixed.instance->dictionary != both.instance->dictionary);
    CHECK(run("ReturnOwner", {object(x), number(4)}).value.reference == x);
    CHECK(run("ConstrainedOwner", {object(x), number(2)}).value.reference == x);
    CHECK(run("Route", {number(0), object(x), object(y)}).value.reference == x);
    CHECK(run("Select", {number(0), object(x), object(y)}, true).value.reference == x);
    CHECK(heap.alive(x) && heap.alive(y) && !heap.alive(a));
    CHECK(run("Select", {number(-1), object(x), object(y)}, true).value.reference == y);
    CHECK(vm.instance_count() == 18);
    CHECK(heap.collect() && !heap.live_count());
    CHECK(vm.invoke(targets.at("ObjectId").spec, {object(x)}).status == 2);
    CHECK(heap.frame_depth() == 0);
    std::printf("NovaCLR generic instances=%zu, collections=%zu, reference identity preserved\n",
                vm.instance_count(), heap.stats().full);
}

void test_version_isolation(const meta::Image& image, const meta::Image& next, Target route) {
    CHECK(image.assembly_identity == next.assembly_identity && image.mvid != next.mvid);
    CHECK(image.sha256 != next.sha256);
    gc::Heap heap;
    const auto left = heap.allocate(8);
    const auto right = heap.allocate(8);
    const std::vector<Value> args{number(0), object(left), object(right)};
    Session updated(next, heap);
    Call previous;
    {
        Session original(image, heap);
        const auto baseline = original.invoke(route.spec, args);
        CHECK(!baseline.status && baseline.method_token == route.method && baseline.value.reference == left);
        previous = baseline.call;
        CHECK(original.invoke_cached(previous, args).instance == baseline.instance);
        CHECK(updated.invoke_cached(previous, args).status == 2 && updated.instance_count() == 0);
        const auto replacement = updated.invoke(route.spec, args);
        CHECK(!replacement.status && replacement.method_token == route.method);
        CHECK(replacement.value.reference == right && replacement.instance != baseline.instance);
        CHECK(original.invoke_cached(replacement.call, args).status == 2);
        CHECK(updated.invoke_cached(replacement.call, args).instance == replacement.instance);
    }
    const auto stale = updated.invoke_cached(previous, args);
    CHECK(stale.status == 2 && !stale.steps && !stale.instance && updated.instance_count() == 1);
    CHECK(updated.invoke(route.spec, args).value.reference == right);
    std::puts("MethodSpec and MethodDef tokens match, cross-version cached calls rejected");
}

void test_mutations(const meta::Image& image, const Targets& targets) {
    const meta::Tables tables(meta::PeView(image.bytes));
    const auto change = [&](const char* name, size_t offset, uint8_t byte, std::vector<Value> args) {
        auto bytes = image.bytes;
        CHECK(offset < bytes.size() && bytes[offset] != byte);
        bytes[offset] = byte;
        const auto mutated = meta::parse_image(bytes.data(), bytes.size());
        gc::Heap heap;
        Session vm(mutated, heap);
        const auto result = vm.invoke(targets.at(name).spec, args);
        CHECK(heap.frame_depth() == 0);
        if (result.status) {
            CHECK(result.steps == 0 && !vm.instance_count());
        }
        return result.status ? -result.status : result.value.scalar;
    };
    const auto spec = targets.at("ClassOnly").spec & 0xffffff;
    const auto signature = tables.blob(tables.get(43, spec, 1));
    CHECK(signature.size == 3);
    CHECK(change("ClassOnly", signature.offset + 2, 8, {number(3)}) == -3);
    CHECK(change("ClassOnly", signature.offset + 1, 2, {object(0)}) == -3);
    const auto offset = [&](const char* name) {
        return image.methods.at((targets.at(name).method & 0xffffff) - 1).il_offset;
    };
    // !!0 and !!1 both close over Int32. Returning !!0 is still invalid IL.
    CHECK(change("Same", offset("Same"), 0x02, {number(4), number(9)}) == -3);
    CHECK(change("Number", offset("Number"), 0x03, {number(3)}) == -3);
    CHECK(change("ObjectId", offset("ObjectId"), 0x16, {object(0)}) == -3);
    CHECK(change("Right", offset("Right"), 0x02, {number(3), number(8)}) == 3);
    const auto owner_shape = [&](const char* name) {
        const auto method_spec = targets.at(name).spec & 0xffffff;
        const auto member = tables.get(43, method_spec, 0) >> 1;
        const auto owner = tables.get(10, member, 0) >> 3;
        return tables.blob(tables.get(27, owner, 0));
    };
    const auto constrained = owner_shape("ConstrainedOwner");
    CHECK(change("ConstrainedOwner", constrained.offset + constrained.size - 1, 8,
                 {number(4), number(7)}) == -3);
    const auto generic = owner_shape("GenericInt");
    CHECK(change("GenericInt", generic.offset + generic.size - 2, 2, {number(1), number(2)}) == -3);
    CHECK(change("GenericInt", offset("GenericInt"), 0x02, {number(1), number(2)}) == -3);
    std::puts("Generic constraint, arity, open type, IL and body variation checks OK");
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 4);
    std::ifstream file(argv[1], std::ios::binary);
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
    CHECK(!bytes.empty());
    const auto image = meta::parse_image(bytes.data(), bytes.size());
    std::ifstream calls(argv[2]);
    Targets targets;
    std::string name;
    Target target{};
    while (calls >> name >> target.spec >> target.method) {
        CHECK(targets.emplace(name, target).second);
    }
    CHECK(calls.eof() && targets.size() == 19);
    test_instances(image, targets);
    test_mutations(image, targets);
    std::ifstream other(argv[3], std::ios::binary);
    std::vector<uint8_t> changed{std::istreambuf_iterator<char>(other), {}};
    CHECK(!changed.empty());
    const auto next = meta::parse_image(changed.data(), changed.size());
    test_version_isolation(image, next, targets.at("Route"));
    return 0;
}
