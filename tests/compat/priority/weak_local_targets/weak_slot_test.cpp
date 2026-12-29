#include "vm/typed/managed_roots.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr::vm::typed;

void check(bool success, int line) {
    if (!success) {
        std::fprintf(stderr, "weak reference slot check failed at line %d\n", line);
        std::exit(EXIT_FAILURE);
    }
}

template<class Action>
void reject(int status, Action action, int line) {
    try {
        action();
    } catch (const StorageError& error) {
        check(error.status == status, line);
        return;
    }
    check(false, line);
}

void output_identity(const char* file_name) {
    std::ifstream file(file_name, std::ios::binary);
    check(file.good(), __LINE__);
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
    const auto image = novaclr::metadata::parse_image(bytes.data(), bytes.size());
    const Module module(image);
    for (const auto& method : image.methods) {
        if (method.type != "WeakLocalCases" || method.name != "AliasAndArgument") continue;
        const auto plan = compile(image, method);
        for (const auto& entry : plan.methods) {
            auto fn = entry.second;
            if (fn.method->name != "ReadArgument") continue;
            verify(module, plan, fn);
            const auto owner = fn.signature.parameters.at(0);
            const auto output = fn.signature.parameters.at(1);
            check(root_bind::local_reference(owner) && root_bind::element(owner) == output, __LINE__);
            uint32_t site = UINT32_MAX;
            for (const auto& ins : fn.code) {
                if (ins.op != 0x6f) continue;
                const auto& call = plan.calls.at(ins.operand);
                if (call.builtin == Builtin::RootOperation && call.owner == owner &&
                    call.id == static_cast<uint32_t>(root_bind::Op::TryGet)) site = ins.il;
            }
            check(site != UINT32_MAX, __LINE__);
            // Change only the writable output from T to an assignable child.
            // Reading via the base is legal, writing a base to the child is not.
            for (const auto& type : module.classes) {
                if (type.second.base != output.token) continue;
                const Type child{Kind::Object, type.first};
                check(module.assignable(output, child), __LINE__);
                fn.signature.parameters.at(1) = child;
                try {
                    verify(module, plan, fn);
                } catch (const novaclr::ir::Error& error) {
                    check(error.status == 3 && error.il_offset == site &&
                          std::string_view(error.reason) == "invalid weak target output", __LINE__);
                    return;
                }
                check(false, __LINE__);
            }
        }
    }
    check(false, __LINE__);
}

void generation_rollover() {
    Plan plan;
    Storage storage(plan);
    ManagedRoots roots(storage);
    const auto original = roots.create_weak({Kind::Null, 0}, false);
    for (uint32_t i = 0; i < 65536; ++i) {
        roots.before_collect();
        storage.collect({});
        roots.after_collect();
        const auto current = roots.create_weak({Kind::Null, 0}, true);
        check(current != original && roots.tracks(current), __LINE__);
    }
    reject(3, [&] { (void)roots.target(original); }, __LINE__);
}

void collect_slots() {
    Plan plan;
    Storage storage(plan);
    ManagedRoots roots(storage);
    const auto live = storage.object(0);
    const auto first = roots.create_weak({Kind::Object, live}, false);
    const auto stale = roots.create_weak({Kind::Null, 0}, true);
    const auto last = roots.create_weak({Kind::Object, live}, true);
    for (uint32_t i = 3; i < 65536; ++i)
        roots.create_weak({Kind::Null, 0}, false);
    reject(7, [&] { roots.create_weak({Kind::Null, 0}, false); }, __LINE__);
    roots.retain(Kind::WeakTarget, first);
    roots.retain(Kind::WeakTarget, last);
    roots.before_collect();
    storage.collect({live});
    roots.after_collect();
    check(!roots.tracks(first) && roots.tracks(last), __LINE__);
    check(roots.target(first).bits == live && roots.target(last).bits == live, __LINE__);
    reject(5, [&] { roots.create_weak({Kind::String, live}, true); }, __LINE__);
    uint32_t newest = 0;
    for (uint32_t i = 2; i < 65536; ++i) {
        newest = roots.create_weak({Kind::Object, live}, false);
        check(newest != stale && newest != last && newest != first, __LINE__);
    }
    reject(7, [&] { roots.create_weak({Kind::Null, 0}, false); }, __LINE__);
    reject(3, [&] { roots.retain(Kind::WeakTarget, stale); }, __LINE__);
    reject(3, [&] { roots.retarget(stale, {Kind::Null, 0}); }, __LINE__);
    reject(3, [&] { (void)roots.target(stale); }, __LINE__);
    reject(3, [&] { (void)roots.tracks(stale); }, __LINE__);
    check(roots.target(newest).bits == live, __LINE__);
    roots.retain(Kind::WeakTarget, newest);
    roots.before_collect();
    storage.collect({});
    roots.after_collect();
    check(!storage.alive(live) && !roots.target(newest).bits, __LINE__);
    check(storage.memory_stats().weak_cleared == 1, __LINE__);
}

}  // namespace

int main(int argc, char** argv) {
    check(argc == 2, __LINE__);
    output_identity(argv[1]);
    collect_slots();
    generation_rollover();
    std::puts("Weak slot lifetime, reuse and stale identity checks passed");
}
