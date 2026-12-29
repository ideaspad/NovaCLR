#include "vm/typed/managed_roots.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using namespace novaclr::vm::typed;

void check(bool passed, int line) {
    if (!passed) {
        std::fprintf(stderr, "weak field failure at line %d\n", line);
        std::exit(EXIT_FAILURE);
    }
}

template<class Action>
void rejected(Action operation, int line) {
    try {
        operation();
    } catch (const StorageError& error) {
        check(error.status == 3, line);
        return;
    }
    check(false, line);
}

void alias_lifetime() {
    constexpr uint32_t type = 0x02000002u, weak = 0x04000001u, scalar = 0x04000002u;
    Plan plan;
    plan.classes[type].instance_supported = true;
    plan.fields[weak] = {root_bind::untyped, type};
    plan.fields[scalar] = {{Kind::I32}, type};
    Storage storage(plan), other(plan);
    ManagedRoots roots(storage);
    const auto owner = storage.object(type);
    const auto foreign = other.object(type);
    const auto target = storage.object(0);
    const auto id = roots.create_weak({Kind::Object, target}, true);
    const auto collect = [&](std::vector<novaclr::gc::Ref> live) {
        roots.before_collect(&live);
        storage.collect(std::move(live));
        roots.after_collect();
    };

    rejected([&] { storage.write(owner, weak, id); }, __LINE__);
    rejected([&] { roots.write_field(storage, owner, scalar, id); }, __LINE__);
    rejected([&] { roots.write_field(other, foreign, weak, id); }, __LINE__);
    check(storage.read(owner, weak) == 0 && other.read(foreign, weak) == 0, __LINE__);

    roots.write_field(storage, owner, weak, id);
    const auto copy = storage.memberwise_clone(owner);
    roots.write_field(storage, owner, weak, 0);
    collect({copy, target});
    check(!storage.alive(owner) && storage.read(copy, weak) == id, __LINE__);
    check(roots.tracks(id) && roots.target(id).bits == target, __LINE__);
    collect({copy});
    check(!storage.alive(target) && !roots.target(id).bits, __LINE__);

    // A frame alias outlives the last owner. Removing it retires the ID.
    roots.retain(Kind::WeakTarget, id);
    collect({});
    check(!storage.alive(copy) && roots.tracks(id), __LINE__);
    collect({});
    const auto replacement = roots.create_weak({Kind::Null, 0}, false);
    check(replacement != id && !roots.tracks(replacement), __LINE__);
    const auto next = storage.object(type);
    roots.write_field(storage, next, weak, replacement);
    rejected([&] { roots.write_field(storage, next, weak, id); }, __LINE__);
    rejected([&] { roots.retarget(id, {Kind::Null, 0}); }, __LINE__);
    check(storage.read(next, weak) == replacement, __LINE__);
    collect({});
    rejected([&] { (void)roots.target(replacement); }, __LINE__);
}

void erased_and_vector_lifetime() {
    constexpr uint32_t owner_type = 0x02000002u, exact = 0x04000001u, erased = 0x04000002u;
    Plan plan;
    plan.classes[owner_type].instance_supported = true;
    plan.fields[exact] = {root_bind::object_ref, owner_type};
    plan.fields[erased] = {{Kind::Object}, owner_type};
    Storage storage(plan);
    ManagedRoots roots(storage);
    const auto owner = storage.object(owner_type);
    const auto vector = root_bind::wrapper_vector(root_bind::object_ref);
    const auto array = storage.object_array(1, vector.token);
    const auto plain = storage.object_array(1);
    const auto collect = [&](std::vector<novaclr::gc::Ref> live, int32_t generation) {
        roots.before_collect(&live);
        storage.collect(std::move(live), generation);
        roots.after_collect();
    };
    // Promote the containers before installing their only edges to the wrapper.
    collect({owner, array, plain}, 0);
    const auto target = storage.object(0);
    const auto id = roots.create_weak({Kind::Object, target}, false, root_bind::object_ref);
    const auto other = roots.create_weak({Kind::Object, target}, false, root_bind::untyped);
    storage.set_object_element(plain, 0, {id, Kind::String});
    roots.write_element(plain, 0, id);
    roots.write_element(array, 0, id);
    roots.write_field(storage, owner, exact, id);
    roots.write_field(storage, owner, erased, id);
    rejected([&] { roots.write_field(storage, owner, exact, other); }, __LINE__);
    try {
        roots.write_element(array, 0, other);
        check(false, __LINE__);
    } catch (const StorageError& error) {
        check(error.status == 6, __LINE__);
    }
    collect({owner, array, plain}, 0);
    check(!storage.alive(target) && !roots.target(id).bits, __LINE__);
    check(storage.read(owner, exact) == id && roots.wrapper_generation(id) == 1, __LINE__);
    for (const auto item : {storage.object_field(owner, erased), storage.object_element(array, 0),
                            storage.object_element(plain, 0)}) {
        check(item.kind == Kind::WeakTarget && item.bits == id, __LINE__);
    }
    // A clone retains the wrapper, even after its owner and both arrays die.
    roots.write_field(storage, owner, exact, 0);
    const auto copy = storage.memberwise_clone(owner);
    roots.write_field(storage, owner, erased, 0);
    collect({copy}, 2);
    check(storage.object_field(copy, erased).bits == id && roots.wrapper_type(id) == root_bind::object_ref, __LINE__);
    collect({}, 2);
    const auto replacement = roots.create_weak({Kind::Null, 0}, false, root_bind::object_ref);
    const auto fresh = storage.object_array(1, vector.token);
    roots.write_element(fresh, 0, replacement);
    rejected([&] { roots.write_element(fresh, 0, id); }, __LINE__);
    check(replacement != id && storage.object_element(fresh, 0).bits == replacement, __LINE__);
}

void field_identity(const char* filename) {
    std::ifstream file(filename, std::ios::binary);
    check(file.good(), __LINE__);
    const std::vector<uint8_t> input{std::istreambuf_iterator<char>(file), {}};
    const auto image = novaclr::metadata::parse_image(input.data(), input.size());
    const Module module(image);
    for (const auto& method : image.methods) {
        if (method.type != "WeakFieldCases" || method.name != "StaticAliases") continue;
        auto plan = compile(image, method);
        auto fn = plan.methods.at(method.token);
        verify(module, plan, fn);
        for (const auto& ins : fn.code) {
            if (ins.op != 0x7e) continue;
            auto& field = plan.fields.at(ins.operand);
            if (!root_bind::local_reference(field.type)) continue;
            // Same wrapper shape, different target. A forged plan must be
            // refused at the very first field load before any observation.
            field.type = root_bind::object_ref;
            try {
                verify(module, plan, fn);
            } catch (const novaclr::ir::Error& error) {
                check(error.status == 3 && error.il_offset == ins.il &&
                      std::string_view(error.reason) == "invalid weak reference declaration", __LINE__);
                return;
            }
            check(false, __LINE__);
        }
    }
    check(false, __LINE__);
}

}  // namespace

int main(int argc, char** argv) {
    check(argc == 2, __LINE__);
    alias_lifetime();
    erased_and_vector_lifetime();
    field_identity(argv[1]);
    std::puts("Weak field clone, reclamation, invalid ownership and exact binding passed");
}
