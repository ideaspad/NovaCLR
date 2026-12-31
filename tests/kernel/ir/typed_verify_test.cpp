#include "il/verify.h"
#include "il/facts.h"
#include "interp/slot_code.h"

#include <cstdio>
#include <cstdlib>

namespace {

using namespace novaclr;
using ir::Kind;
using ir::ManagedBinding;
using M = ir::ManagedOp;
using ir::ValueType;
using std::uint32_t;
using Code = std::vector<std::uint8_t>;

constexpr ValueType integer{Kind::I32, 8};
constexpr ValueType typed{Kind::TypedRef, 0x16};
constexpr ValueType type_handle{Kind::Value, 101};
constexpr ValueType argument_handle{Kind::Value, 102};
constexpr ValueType iterator{Kind::Value, 103};

void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "Typed verifier: %s\n", what);
        std::exit(1);
    }
}

// Closed test symbols, independent of the metadata loader and QCall table.
ManagedBinding bind(void* context, M op, uint32_t token, uint32_t) {
    const uint32_t id = (token & 0xff) == 1 ? 8 : 9;
    switch (op) {
    case M::MkRefAny: return {id, {Kind::ByRef, id}, typed, {}};
    case M::RefAnyVal: return {id, typed, {Kind::ByRef, id}, {}};
    case M::RefAnyType: return {token, typed, type_handle, {}};
    case M::Arglist: return {token, {}, argument_handle, {}};
    case M::Box: return {typed.type, {Kind::Ref, 7}, typed, {}};
    case M::StoreStatic: return {1, {}, typed, {}};
    case M::Call: case M::CallVirt: case M::NewObject: return *static_cast<ManagedBinding*>(context);
    default: throw Failure{Error::InternalError, "Unexpected test binding"};
    }
}

il::ManagedInput signature() {
    il::ManagedInput input{};
    input.result = integer;
    input.arguments = {integer};
    input.primitive = [](void*, std::uint8_t code) { return static_cast<uint32_t>(code); };
    input.describe = [](void*, uint32_t id) { return ValueType{Kind::I32, id}; };
    input.argument_handle_type = argument_handle.type;
    input.argument_iterator_type = iterator.type;
    input.bind = bind;
    return input;
}

ir::CheckedMethod verify(const Code& code, const il::ManagedInput& input, ManagedBinding call = {}) {
    return il::verify({{code.data(), static_cast<uint32_t>(code.size())},
                       static_cast<uint32_t>(input.arguments.size()),
                       static_cast<uint32_t>(input.locals.size()), 4, true,
                       input.result.kind != Kind::Void, &call, nullptr, &input});
}

template<class F>
void rejected(F action, uint32_t offset, Error code = Error::InternalError) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code != code || failure.il_offset != offset) {
            throw;
        }
        return;
    }
    check(false, "invalid input accepted");
}

void typed_references() {
    auto input = signature();
    input.locals = {typed};
    const auto result = verify({0x0f, 0, 0xc6, 1, 0, 0, 2, 0x0a, 6,
                                0xc2, 1, 0, 0, 2, 0x4a, 0x2a}, input);
    const auto& read = result.sites.at(4);
    check(read.op == M::RefAnyVal && read.source == 2 && read.destination == 2 &&
          read.roots == std::vector<ir::Root>{{1, typed}, {2, typed}}, "lost typed roots");
    auto encoded = interp::encode(result);
    encoded.sites[4].binding.symbol = 9;
    rejected([&] { interp::verify_encoding(result, encoded); }, 9);
    auto invalid = result;
    invalid.sites[4].roots.pop_back();
    rejected([&] { interp::encode(invalid); }, 9);
    invalid = result;
    invalid.sites[1].binding.owner.readonly_byref = true;
    rejected([&] { interp::encode(invalid); }, 2);

    // Keep a mismatching but valid requested type. Execution must perform
    // the comparison and deliver InvalidCastException at IL_0007.
    const auto mismatch = verify({0x0f, 0, 0xc6, 1, 0, 0, 2,
                                  0xc2, 2, 0, 0, 2, 0x26, 0x16, 0x2a}, input);
    check(interp::encode(mismatch).sites.back().binding.symbol == 9, "lost requested referent");
    const auto token = verify({0x0f, 0, 0xc6, 1, 0, 0, 2, 0xfe, 0x1d, 0x28, 1, 0, 0, 6, 0x2a},
                              input, {1, {}, integer, {type_handle}});
    const auto fact = interp::encode(token).sites.back().input_facts.at(0);
    check(fact.kind == ir::FactKind::TypeToken && fact.bits == 8, "lost exact type tag");
    input.arguments.push_back({Kind::I32, 9});
    const auto merged = verify({2, 0x2d, 9, 0x0f, 0, 0xc6, 1, 0, 0, 2, 0x2b, 7,
                                0x0f, 1, 0xc6, 2, 0, 0, 2, 0xfe, 0x1d, 0x28, 1, 0, 0, 6, 0x2a},
                               input, {1, {}, integer, {type_handle}});
    check(interp::encode(merged).sites.back().input_facts.at(0).kind == ir::FactKind::Unknown,
          "merged typed references retain incompatible tags");
    rejected([&] { verify({0x0f, 0, 0xc6, 2, 0, 0, 2, 0x26, 0x16, 0x2a}, input); },
             2, Error::BadImage);
    rejected([&] { verify({0x12, 0, 0x26, 0x16, 0x2a}, input); }, 0, Error::Unsupported);
    input.arguments = {{Kind::ByRef, 8, true}};
    rejected([&] { verify({2, 0xc6, 1, 0, 0, 2, 0x26, 0x16, 0x2a}, input); }, 1, Error::BadImage);
    input.arguments = {typed};
    const Code actual{2, 0x28, 1, 0, 0, 6, 0x2a};
    const auto pass = verify(actual, input, {1, {}, integer, {typed}});
    check(interp::encode(pass).sites.back().count == 1, "direct typed argument");
    rejected([&] { verify({2, 0x8c, 1, 0, 0, 2, 0x26, 0x16, 0x2a}, input); }, 1, Error::Unsupported);
    rejected([&] { verify({2, 0x80, 1, 0, 0, 4, 0x16, 0x2a}, input); }, 1, Error::Unsupported);
    input.result = typed;
    rejected([&] { verify({2, 0x2a}, input); }, 1, Error::Unsupported);
}

void argument_lists() {
    auto input = signature();
    const Code list{0xfe, 0, 0x26, 0x16, 0x2a};
    rejected([&] { verify(list, input); }, 0, Error::BadImage);
    input.vararg_method = true;
    const auto result = verify(list, input);
    const auto encoded = interp::encode(result);
    const auto& site = encoded.sites.front();
    check(site.op == M::Arglist && site.count == 0 && site.source == 0 &&
          site.destination == 1 && site.result == argument_handle, "argument frame producer");
    const Code forward{0xfe, 0, 0x28, 1, 0, 0, 6, 0x2a};
    ManagedBinding call{1, {}, integer, {argument_handle}};
    rejected([&] { verify(forward, input, call); }, 2, Error::Unsupported);
    input.result = argument_handle;
    rejected([&] { verify({0xfe, 0, 0x2a}, input); }, 2, Error::Unsupported);
    input = signature();
    input.locals = {iterator};
    rejected([&] { verify({0x12, 0, 0x16, 0x17, 0xfe, 0x18, 0x16, 0x2a}, input); },
             4, Error::Unsupported);
    rejected([&] { verify({0x0f, 0, 0x12, 0, 0x17, 0xfe, 0x17, 0x16, 0x2a}, input); },
             5, Error::Unsupported);
    input.locals.clear();
    call = {1, {}, integer, {integer, integer}};
    call.vararg_start = 1;
    const Code invoke{0x17, 0x18, 0x28, 1, 0, 0, 6, 0x2a};
    const auto method = verify(invoke, input, call);
    auto code = interp::encode(method);
    check(code.sites.front().count == 2 && code.sites.front().input_facts.size() == 2 &&
          code.sites.front().binding.vararg_start == 1, "variable argument boundary");
    code.sites.front().binding.vararg_start = 2;
    rejected([&] { interp::verify_encoding(method, code); }, 2);
    for (auto start : {0u, 2u}) {
        call.vararg_start = start;
        interp::encode(verify(invoke, input, call));
    }
    call.vararg_start = 3;
    rejected([&] { verify(invoke, input, call); }, 2, Error::BadImage);
    call.vararg_start = 1;
    call.parameters.back() = {Kind::I32, 5};
    rejected([&] { verify(invoke, input, call); }, 2, Error::Unsupported);
}

void iterator_proofs() {
    using ir::Fact;
    using ir::FactKind;
    using ir::Op;
    const Fact active{FactKind::ActiveIterator};
    const Fact more{FactKind::NonEmptyIterator};
    const Fact word{FactKind::NonzeroWord};
    check(ir::meet_fact(active, more) == active && ir::meet_fact(more, active) == active &&
          ir::meet_fact(more, {}).kind == FactKind::Unknown, "iterator state widening");
    check(il::branch_taken(Op::Brtrue, word, {}) == true &&
          il::branch_taken(Op::Brfalse, word, {}) == false &&
          !il::branch_taken(Op::Beq, word, word).has_value() &&
          !il::branch_taken(Op::Bgt, word, {FactKind::I32, 0}).has_value() &&
          il::fold(Op::Add, word, {FactKind::I32, 1}).kind == FactKind::Unknown,
          "truth-only result used as an integer");
    auto input = signature();
    input.arguments = {{Kind::ByRef, iterator.type}};
    const Code next{2, 0x28, 1, 0, 0, 6, 0x26, 0x17, 0x2a};
    ManagedBinding producer{1, iterator, typed, {}};
    producer.argument_frame = true;
    rejected([&] { verify(next, input, producer); }, 1, Error::Unsupported);
    producer.returns_typed_reference = true;
    const auto accepted = verify(next, input, producer);
    auto checked = interp::encode(accepted);
    checked.sites.back().binding.returns_typed_reference = false;
    rejected([&] { interp::verify_encoding(accepted, checked); }, 1);
    auto forged = accepted;
    forged.sites.back().binding.returns_typed_reference = false;
    rejected([&] { interp::encode(forged); }, 1);
    ManagedBinding call{1, iterator, integer, {}};
    call.argument_frame = true;
    const Code test{2, 0x28, 1, 0, 0, 6, 0x2d, 2, 0x16, 0x2a, 0x17, 0x2a};
    check(verify(test, input, call).proofs.empty(), "active frame alone proves no count");
    call.nonzero_result = true;
    const auto valid = verify(test, input, call);
    check(valid.proofs.size() == 1 && valid.proofs.front().taken, "missing iterator branch proof");
    auto encoded = interp::encode(valid);
    encoded.sites.back().binding.nonzero_result = false;
    rejected([&] { interp::verify_encoding(valid, encoded); }, 1);
    call.argument_frame = false;
    rejected([&] { verify(test, input, call); }, 1, Error::BadImage);
}

}  // namespace

int main() {
    try {
        typed_references();
        argument_lists();
        iterator_proofs();
    } catch (const novaclr::Failure& failure) {
        std::fprintf(stderr, "Typed verifier: %s IL_%04x\n", failure.reason, failure.il_offset);
        return 1;
    }
    return 0;
}
