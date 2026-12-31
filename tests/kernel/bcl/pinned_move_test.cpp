#include "bcl/net10/pinned_move.h"
#include "bcl/net10/pinned_arguments.h"
#include "types/pinned_local.h"
#include "bcl/net10/managed_services.h"
#include "bcl/net10/service_catalog.h"
#include "il/verify.h"
#include "interp/slot_code.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"

#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::bcl::net10;
using Index = std::uint32_t;

void check(bool ok, const char* message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}

template<class Operation>
void rejects(Operation op) {
    try {
        op();
    } catch (const Failure& failure) {
        if (failure.code == Error::Unsupported) {
            return;
        }
        throw;
    }
    throw std::runtime_error("expected access denial");
}

void exercise_borrows(types::InstantiationTable& table, const ir::ManagedSite& site) {
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::CallStack stack(2, 8);
    stack.enter({1, 0x06000369, 6, 0}, nullptr, 0);
    vm::ManagedValues values(stack, heap.heap());
    values.push();
    const auto array = table.szarray(table.primitive(5));
    const auto destination = heap.allocate(array, 4);
    const auto source = heap.allocate(array, 4);
    const auto dst = vm::ManagedAccess::elements(heap.heap(), destination, 0, 4);
    const auto src = vm::ManagedAccess::elements(heap.heap(), source, 0, 4);
    src.store_bits(0x12345678);
    values.set_address(0, dst);
    values.set_address(1, src.read_only());
    values.set_bits(2, 4);
    for (Index i = 0; i < 3; ++i) {
        values.copy(3 + i, i);
    }
    const auto collect = [&] {
        std::vector<gc::ObjectRef> roots;
        values.visit_roots([&](std::uintptr_t address, std::uint64_t generation) {
            roots.push_back({address, generation});
        });
        heap.heap().collect(roots.data(), roots.size());
    };
    collect();
    check(heap.heap().alive(source) && heap.heap().alive(destination), "byref owner lost");
    const auto move = [&] { execute_service(site, values, heap, layouts); };
    values.set_bits(3, destination.address);
    rejects(move);
    values.set_address(3, dst.read_only());
    rejects(move);
    check(dst.load_bits() == 0, "unauthorized write");
    values.copy(3, 0);
    move();
    check(dst.load_bits() == 0x12345678, "service copy");
    values.discard();
    stack.discard();
    collect();
    check(!heap.heap().alive(source) && !heap.heap().alive(destination), "owner retained after frame");
}

void exercise_clear(types::InstantiationTable& table, const ir::ManagedSite& site) {
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::CallStack stack(1, 4);
    stack.enter({1, 1, 4, 0}, nullptr, 0);
    vm::ManagedValues values(stack, heap.heap());
    values.push();
    constexpr auto count = vm::ManagedAccess::max_batch_bytes + 3;
    const auto array = table.szarray(table.primitive(5));
    const auto owner = heap.allocate(array, count + 2);
    const auto dst = vm::ManagedAccess::elements(heap.heap(), owner, 0, count + 2);
    dst.slice(0, 2).store_bits(0x3c4f);
    dst.slice(count, 2).store_bits(0x7eff);
    const auto clear = [&] { execute_service(site, values, heap, layouts); };
    values.set_address(2, dst.read_only());
    values.set_bits(3, 0);
    rejects(clear);
    values.set_bits(2, 0);
    rejects(clear);
    values.set_address(2, dst.slice(1, count));
    values.set_bits(3, count);
    std::vector<gc::ObjectRef> roots;
    values.visit_roots([&](std::uintptr_t p, std::uint64_t generation) {
        roots.push_back({p, generation});
    });
    heap.heap().collect(roots.data(), roots.size());
    check(heap.heap().alive(owner), "Clear lost the array owner");
    clear();
    check(dst.slice(0, 2).load_bits() == 0x004f && dst.slice(count, 2).load_bits() == 0x7e00,
          "Clear crossed a sentinel");
    values.clear(2);
    heap.heap().collect(nullptr, 0);
    check(!heap.heap().alive(owner), "Clear retained an owner");
}

void check_clear(types::InstantiationTable& table) {
    using il::Code;
    const auto& scope = table.scope();
    const auto& image = scope.image(0);
    const auto& tables = image.tables();
    const auto buffer = scope.find_type(0, "System", "Buffer");
    Index wrapper = 0, pinvoke = 0;
    for (auto row = tables.column(buffer.token, 5); row < tables.column(buffer.token + 1, 5); ++row) {
        const auto method = image.method(0x06000000 + row);
        if (method.name == "ZeroMemoryInternal") {
            auto& token = method.rva ? wrapper : pinvoke;
            check(!token, "ambiguous Clear signature");
            token = method.token;
        }
    }
    check(wrapper && pinvoke, "missing Clear declarations");
    const auto caller = table.entry({0, wrapper});
    const auto target = table.entry({0, pinvoke});
    const auto proof = prove_pinned_move(table, caller);
    check(proof.has_value() && !prove_pinned_move(table, target), "unexpected Clear projection");
    rejects([&] { classify_service(scope, {0, pinvoke}); });

    const auto body = image.body(wrapper);
    auto locals = types::declared_locals(table, caller).parameters;
    auto code = il::decode(body.il);
    const auto verify = [&] { return pinned_arguments::prove(locals, 2, code, body.max_stack); };
    const auto call = verify();
    check(call.token == pinvoke && code.size() == 10 && locals.size() == 1 && locals[0].pinned,
          "unexpected Clear lifetime");
    rejects([&] { proof->binding(ir::ManagedOp::Call, pinvoke, call.offset + 1); });
    rejects([&] { proof->binding(ir::ManagedOp::CallVirt, pinvoke, call.offset); });
    auto plan = prepare::plan_managed(table, caller);
    check(plan.methods.size() == 1, "Clear compiled an import body");
    auto& checked = plan.methods.front().checked;
    proof->validate(checked);
    auto& site = checked.sites.back();
    check(site.binding.symbol == target && site.binding.service == static_cast<Index>(Service::ClearBytes),
          "wrong Clear target");
    validate_restricted_site(table, caller, site);
    exercise_clear(table, site);
    interp::verify_encoding(checked, interp::encode(checked));
    const auto original = site;
    site.roots.pop_back();
    rejects([&] { proof->validate(checked); });
    site = original;
    site.binding.service = static_cast<Index>(Service::MoveBytes);
    rejects([&] { proof->validate(checked); });
    rejects([&] { validate_restricted_site(table, caller, site); });
    site = original;

    // Exercise symbolic lifetime checks separately from service identity.
    const auto original_code = code;
    code[3].code = Code::Nop; // missing pin projection
    rejects(verify);
    code = original_code;
    code[4].operand = 0; // a second destination in place of length
    rejects(verify);
    code = original_code;
    code[6].operand = 1; // nonzero value cannot release a pin
    rejects(verify);
    code = original_code;
    code[8].code = Code::Nop; // no release
    rejects(verify);
    code = original_code;
    code[8].code = Code::Call; // second consumer
    code[8].operand = pinvoke;
    rejects(verify);
    code = original_code;
    locals[0].pinned = false;
    rejects(verify);
    locals[0].pinned = true;
    locals[0].children[0].element = 8;
    rejects(verify);
}

void run(const char* core_path) {
    std::ifstream file(core_path, std::ios::ate | std::ios::binary);
    const auto size = static_cast<std::streamoff>(file.tellg());
    check(size > 0 && size <= UINT32_MAX, "expected CoreLib");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    file.seekg(0);
    file.read(reinterpret_cast<char*>(bytes.data()), size);
    check(file.good(), "reading CoreLib");
    const loader::FrameworkInput core({bytes.data(), static_cast<Index>(bytes.size())},
                                      "win-x64", loader::FrameworkRole::CoreLib);
    const types::BindingScope scope({&core.image()}, {&core});
    types::InstantiationTable types(scope);
    // Independent PEReader inspection of win-x64 10.0.14 associates these
    // MethodDefs with the byref wrapper and its sole pinvoke call.
    constexpr types::Definition wrapper{0, 0x06000369};
    constexpr types::Definition pinvoke{0, 0x0600035f};
    const auto caller = types.entry(wrapper);
    auto proof = prove_pinned_move(types, caller);
    check(proof.has_value(), "missing borrow proof");
    check(!prove_pinned_move(types, types.entry(pinvoke)), "projected raw target");
    rejects([&] { classify_service(scope, pinvoke); });
    rejects([&] { proof->binding(ir::ManagedOp::Call, wrapper.token, 11); });
    rejects([&] { proof->binding(ir::ManagedOp::Call, pinvoke.token, 10); });
    rejects([&] { proof->binding(ir::ManagedOp::CallVirt, pinvoke.token, 11); });
    const types::BindingScope ordinary({&core.image()});
    types::InstantiationTable other(ordinary);
    check(!prove_pinned_move(other, other.entry(wrapper)), "untrusted scope");

    const auto body = core.image().body(wrapper.token);
    const auto byte = types.primitive(5);
    il::ManagedInput input;
    input.arguments = {{ir::Kind::ByRef, byte}, {ir::Kind::ByRef, byte},
                       {ir::Kind::NativeInt, types.primitive(0x19)}};
    input.bind = [](void* context, ir::ManagedOp op, Index token, Index offset) {
        return static_cast<PinnedMoveProof*>(context)->binding(op, token, offset);
    };
    auto verified = il::verify({proof->il(), 3, 0, body.max_stack, body.init_locals,
                                false, &*proof, nullptr, &input});
    proof->validate(verified);
    check(verified.instructions.size() == 19 && verified.sites.size() == 4, "instruction count");
    auto& site = verified.sites.back();
    check(site.il_offset == 11 && types.method(site.binding.symbol).definition == pinvoke &&
          site.binding.service == static_cast<Index>(Service::MoveBytes), "wrong service edge");
    const auto encoded = interp::encode(verified);
    interp::verify_encoding(verified, encoded);
    const auto plan = prepare::plan_managed(types, caller);
    check(plan.methods.size() == 1 && plan.methods.front().id == caller, "unexpected plan edge");
    proof->validate(plan.methods.front().checked);
    exercise_borrows(types, site);
    check_clear(types);

    const auto original = site;
    site.roots.pop_back();
    rejects([&] { proof->validate(verified); });
    site = original;
    site.binding.parameters[0] = site.binding.parameters[2];
    rejects([&] { proof->validate(verified); });
    site = original;
    verified.instructions[3].op = ir::Op::ConvU;
    rejects([&] { proof->validate(verified); });
    verified.instructions[3].op = ir::Op::Nop;
    proof->validate(verified);
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2, "usage: pinned_move_test System.Private.CoreLib.dll");
        run(argv[1]);
        std::puts("Pinned move projection and root checks passed");
        return 0;
    } catch (const Failure& error) {
        std::fprintf(stderr, "%s, token=%08x il=%08x\n", error.reason, error.token, error.il_offset);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
