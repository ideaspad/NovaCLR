#include "metadata/image.h"
#include "threading/identity.h"
#include "vm/typed/linked_scalar.h"
#include "vm/typed/module_index.h"

#include <cstdint>
#include <cstdio>
#include <exception>
#include <fstream>
#include <stdexcept>
#include <thread>
#include <vector>

namespace {
namespace metadata = novaclr::metadata;
namespace typed = novaclr::vm::typed;

void require(bool condition, const char* label) {
    if (!condition) throw std::runtime_error(label);
}

metadata::Image load(const char* path) {
    std::ifstream file(path, std::ios::ate | std::ios::binary);
    const auto size = static_cast<std::streamoff>(file.tellg());
    require(size > 0 && size <= 64 * 1024 * 1024, "invalid image size");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    file.seekg(0);
    require(static_cast<bool>(file.read(reinterpret_cast<char*>(bytes.data()), size)), "short image");
    return metadata::parse_image(bytes.data(), bytes.size());
}

template<class F>
void reject(F verify) {
    try {
        verify();
    } catch (const novaclr::ir::Error& error) {
        if (error.status == 3) return;
        throw;
    }
    throw std::runtime_error("accepted an inconsistent thread identity edge");
}

const typed::LinkedFunction& root(const typed::Plan& plan, const char* name) {
    for (const auto& entry : plan.linked_calls) {
        const auto& body = entry.second->root();
        if (body.function.method->name == name) return body;
    }
    throw std::runtime_error(name);
}

void check_current(const typed::LinkedFunction& getter) {
    using Field = typed::LinkedField;
    using Kind = typed::LinkedKind;
    require(getter.current_thread() && getter.edges.size() == 2 &&
            getter.edges.at(0).field == Field::CurrentThread && getter.edges.at(9).target,
            "missing Thread static read or initialization");
    const auto& init = *getter.edges.at(9).target;
    require(init.current_thread(true) && init.edges.size() == 3 &&
            init.edges.at(4).kind == Kind::ThreadHandle && init.edges.at(9).kind == Kind::GetCurrentThread &&
            init.edges.at(16).field == Field::CurrentThread, "missing current Thread transition or store");
    typed::verify_linked(getter);
    typed::verify_linked(init);

    auto corrupt = getter;
    const auto verify = [&] { typed::verify_linked(corrupt); };
    corrupt.edges.at(0).field = Field::ManagedThreadId;
    reject(verify);
    corrupt = getter;
    corrupt.edges.at(9).target = &getter;
    reject(verify);
    corrupt = getter;
    corrupt.function.code.at(2).target = 0;
    reject(verify);
    corrupt = init;
    corrupt.function.locals.front() = {typed::Kind::Object};
    reject(verify);
    corrupt = init;
    corrupt.edges.at(4).signature.result.token = init.function.owner;
    reject(verify);
    corrupt = init;
    corrupt.edges.at(9).service = init.edges.at(4).service;
    reject(verify);
    corrupt = init;
    corrupt.edges.at(16).kind = Kind::LoadField;
    reject(verify);
}

void check_liveness(const typed::LinkedFunction& alive) {
    using Field = typed::LinkedField;
    using Kind = typed::LinkedKind;
    require(alive.thread_alive() && alive.edges.size() == 1 && alive.edges.at(1).target, "missing IsAlive");
    const auto& state = *alive.edges.at(1).target;
    require(state.thread_state() && state.edges.size() == 3 && state.edges.at(1).target &&
            state.edges.at(6).kind == Kind::ThreadStateQuery && state.edges.at(6).service &&
            state.edges.at(6).data == std::vector<std::uint32_t>{0, 16} && state.edges.at(12).target,
            "missing Thread state, QCall or KeepAlive");
    const auto& native = *state.edges.at(1).target;
    const auto& keep = *state.edges.at(12).target;
    require(keep.thread_keep_alive() && native.thread_native() && native.edges.at(25).target &&
            native.edges.at(1).field == Field::ThreadIdentity && native.edges.at(7).field == Field::NativeZero &&
            native.edges.at(14).kind == Kind::UnsupportedBranch && native.edges.at(19).kind == Kind::UnsupportedBranch,
            "missing managed handle or lifetime");
    const auto& ctor = *native.edges.at(25).target;
    require(ctor.thread_handle_ctor() && ctor.edges.at(2).field == Field::ThreadHandleValue,
            "missing managed ThreadHandle store");
    for (const auto* frame : {&alive, &state, &native, &ctor, &keep}) typed::verify_linked(*frame);

    auto corrupt = alive;
    const auto verify = [&] { typed::verify_linked(corrupt); };
    corrupt.function.code.at(2).operand = 0;
    reject(verify);
    corrupt = alive;
    corrupt.edges.at(1).target = &native;
    reject(verify);
    corrupt = state;
    corrupt.edges.at(6).service = alive.function.method;
    reject(verify);
    corrupt = state;
    corrupt.edges.at(6).data.at(1) = 0;
    reject(verify);
    corrupt = state;
    corrupt.edges.erase(12);
    reject(verify);
    corrupt = native;
    corrupt.edges.at(1).field = Field::ManagedThreadId;
    reject(verify);
    corrupt = native;
    corrupt.edges.at(7).field = Field::ThreadIdentity;
    reject(verify);
    corrupt = native;
    corrupt.function.code.at(4).target = 0;
    reject(verify);
    corrupt = native;
    corrupt.edges.at(25).target = &keep;
    reject(verify);
    corrupt = ctor;
    corrupt.edges.at(2).field = Field::StringHandlePointer;
    reject(verify);
    corrupt = ctor;
    corrupt.function.code.front().il = 1;
    reject(verify);
}

void check_plans(const metadata::Image& app, typed::Plan& direct,
                 const typed::Plan& wrapper, const typed::Plan& captured) {
    const typed::Module module(app);
    require(direct.calls.size() == 1, "expected a single direct service");
    auto& call = direct.calls.begin()->second;
    require(call.builtin == typed::Builtin::LinkedCurrentManagedThreadId && call.id,
            "missing authenticated InternalCall");
    const auto original = call;
    const auto verify = [&] { typed::verify(module, direct, direct.methods.at(direct.entry)); };
    verify();
    call.builtin = typed::Builtin::LinkedExitCode;
    reject(verify);
    call = original;
    ++call.id;
    reject(verify);
    call = original;
    verify();

    require(wrapper.linked_calls.size() == 1 && captured.linked_calls.size() == 2, "missing linked readers");
    auto body = wrapper.linked_calls.begin()->second->root();
    require(body.edges.size() == 1 && body.edges.begin()->second.kind == typed::LinkedKind::CurrentManagedThreadId,
            "missing CoreLib service");
    typed::verify_linked(body);
    body.edges.begin()->second.service = body.function.method;
    reject([&] { typed::verify_linked(body); });

    check_current(root(captured, "get_CurrentThread"));
    auto reader = root(captured, "get_ManagedThreadId");
    require(reader.edges.size() == 1 && reader.edges.begin()->second.field == typed::LinkedField::ManagedThreadId,
            "missing managed thread field");
    typed::verify_linked(reader);
    reader.edges.begin()->second.field = typed::LinkedField::ListSize;
    reject([&] { typed::verify_linked(reader); });
}

void run(char** argv) {
    const auto app = load(argv[1]);
    const auto runtime = load(argv[2]);
    const auto core = load(argv[3]);
    const auto thread = load(argv[4]);
    typed::ModuleIndex index;
    const auto compile = [&](const char* name) {
        const metadata::Method* method = nullptr;
        require(metadata::resolve_method(app, "Entry", name, "i32(i32)", method) == 0, name);
        return index.compile(app, *method, {&app, &runtime, &core, &thread});
    };
    auto direct = compile("Identity");
    const auto wrapper = compile("Read");
    const auto captured = compile("Captured");
    auto object = compile("ObjectId");
    require(object.reference_statics, "Thread static persistence");
    object.reference_statics = false;
    reject([&] { typed::verify(typed::Module(app), object, object.methods.at(object.entry)); });
    const auto twice = compile("Twice");
    const auto saved = compile("SavedState");
    check_plans(app, direct, wrapper, captured);
    check_liveness(root(twice, "get_IsAlive"));
    check_liveness(root(saved, "get_IsAlive"));

    // Both threads reuse the very same verified frames and managed statics.
    // Start/join transfer exclusive access. No ABI context crosses threads.
    typed::StaticState state;
    const auto invoke = [&](const typed::Plan& plan, std::int32_t value = 0) {
        return typed::execute(plan, &value, 1, 100000, 64, &state);
    };
    const auto identity = [&] {
        const auto id = invoke(direct);
        require(id > 0 && static_cast<std::uint32_t>(id) == novaclr::threading::require_thread_id() &&
                invoke(wrapper) == id, "wrong execution identity");
        return id;
    };
    const auto owner = identity();
    require(invoke(twice, 13) == 13 && invoke(captured, 1) == owner && invoke(saved) == 3, "owner publication");
    std::int32_t worker = 0;
    std::exception_ptr failure;
    std::thread other([&] {
        try {
            worker = identity();
            require(worker != owner && invoke(twice, -17) == -17 && invoke(captured) == owner &&
                    invoke(saved) == 1, "foreign live Thread");
            require(invoke(captured, 1) == worker && invoke(saved) == 3, "worker publication");
        } catch (...) {
            failure = std::current_exception();
        }
    });
    other.join();
    if (failure) std::rethrow_exception(failure);
    require(identity() == owner && invoke(captured) == worker && invoke(saved) == 0 &&
            invoke(twice, 21) == 21, "foreign terminated Thread");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 5) return 2;
    try {
        run(argv);
        std::puts("PASS Thread identity, IsAlive, shared plans, collection, termination and 34 verifier refusals");
        return 0;
    } catch (const novaclr::ir::Error& error) {
        std::fprintf(stderr, "status=%d token=%08X IL_%04X %s\n",
                     error.status, error.token, error.il_offset, error.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
