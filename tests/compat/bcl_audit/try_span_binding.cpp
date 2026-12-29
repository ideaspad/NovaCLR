#include "vm/typed/linked_try_span.h"
#include "vm/typed/local_method_spec.h"

#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::vm::typed;

void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

Image image(const char* path) {
    std::ifstream stream(path, std::ios::binary);
    check(stream.good(), "missing implementation image");
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(stream), {}};
    return metadata::parse_image(bytes.data(), bytes.size());
}

struct Site {
    const Method& caller;
    uint32_t operand;
    LinkedArguments scope;
};

Site site(const Module& linq) {
    for (const auto& caller : linq.image.methods) {
        if (caller.name != "Sum" || caller.type != "System.Linq.Enumerable" ||
            caller.parameter_count != 1 || caller.calling_convention != 0x10) continue;
        Function fn;
        fn.method = &caller;
        decode(linq, fn);
        for (const auto& ins : fn.code) {
            if (ins.op != 0x28 || ins.operand >> 24 != 43) continue;
            const auto parent = linq.tables.get(43, ins.operand & 0xffffffu, 0);
            if ((parent & 1) || linq.image.methods.at((parent >> 1) - 1).name != "TryGetSpan") continue;
            return {caller, ins.operand, {{}, {8, 8}}};
        }
    }
    throw std::runtime_error("missing Sum -> TryGetSpan");
}

template<class F>
void reject(F action, const char* label) {
    try {
        action();
    } catch (const metadata::ParseError& e) {
        check(e.status >= 3 && e.status <= 5, "unexpected metadata error");
        std::cout << "rejected " << label << " status=" << e.status << '\n';
        return;
    } catch (const ir::Error& e) {
        check(e.status == 3 || e.status == 5, "unexpected IL error");
        std::cout << "rejected " << label << " status=" << e.status << '\n';
        return;
    }
    throw std::runtime_error(label);
}

using Bytes = std::vector<uint8_t>;

void write_token(Bytes& bytes, size_t at, uint32_t token) {
    for (unsigned i = 0; i < 4; ++i) bytes.at(at + i) = static_cast<uint8_t>(token >> (i * 8));
}

// Reparse each mutant so all checked views refer to the new image. Never
// edit the installed binaries, a published plan or a live registry.
void mutations(const Module& linq, const Module& core) {
    const auto call = site(linq);
    const auto target = local_i4_spec(linq, call.caller, call.operand, call.scope).method;
    Function body;
    body.method = target;
    decode(linq, body);
    const auto& t = linq.tables;
    const auto& initial = linq.image.bytes;
    const auto test = [&](const Bytes& data) {
        const auto copy = metadata::parse_image(data.data(), data.size());
        const Module source(copy);
        const auto& from = copy.methods.at((call.caller.token & 0xffffffu) - 1);
        return LinkedTrySpan(source, core, from, call.operand, call.scope).target().name == target->name;
    };
    reject([&] { LinkedTrySpan(linq, linq, call.caller, call.operand, call.scope); }, "wrong CoreLib");
    auto scope = call.scope;
    scope.method[0] = 10;
    reject([&] { LinkedTrySpan(linq, core, call.caller, call.operand, scope); }, "mixed Int64 and Int32 closure");
    const auto row = target->token & 0xffffffu;
    auto bytes = initial;
    bytes.at(t.offset(8, t.get(6, row, 5) + 1, 0)) = 0;
    reject([&] { test(bytes); }, "missing out");
    bytes = initial;
    const auto locals = t.blob(t.get(17, target->local_signature & 0xffffffu, 0));
    bytes.at(locals.offset + locals.size - 1) = 8;
    reject([&] { test(bytes); }, "wrong local");
    bytes = initial;
    const auto declaration = t.blob(t.get(6, row, 4));
    bytes.at(declaration.offset + 3) = 8;
    reject([&] { test(bytes); }, "wrong return type");

    uint32_t get_type = 0;
    std::vector<Instruction> handles, specs;
    for (const auto& ins : body.code) {
        if (ins.op == 0x6f) get_type = ins.operand;
        if (ins.op == 0xd0) handles.push_back(ins);
        if (ins.op == 0x28 && ins.operand >> 24 == 43) specs.push_back(ins);
    }
    check(get_type && handles.size() == 2 && specs.size() == 3, "unexpected TryGetSpan dependencies");
    const auto member = get_type & 0xffffffu;
    bytes = initial;
    const auto signature = t.blob(t.get(10, member, 2));
    bytes.at(signature.offset + 2) = 0x11;
    reject([&] { test(bytes); }, "wrong GetType signature");
    bytes = initial;
    const auto args = t.blob(t.get(43, specs.front().operand & 0xffffffu, 1));
    bytes.at(args.offset + args.size - 2) = 0x13;
    reject([&] { test(bytes); }, "method parameter changed to type parameter");
    bytes = initial;
    write_token(bytes, target->il_offset + handles.front().il + 1, handles.back().operand);
    reject([&] { test(bytes); }, "rebound handle");
    bytes = initial;
    write_token(bytes, target->il_offset + specs.front().il + 1, specs[1].operand);
    reject([&] { test(bytes); }, "rebound Unsafe.As");
    bytes = initial;
    const auto list_spec = metadata::read_type_spec(linq.pe, t, handles.back().operand, {0, 1});
    const auto list_ref = list_spec.type.children.at(0).type_token & 0xffffffu;
    const auto facade = t.get(1, list_ref, 0) >> 2;
    bytes.at(t.offset(35, facade, 0)) ^= 1u;
    reject([&] { test(bytes); }, "wrong List facade version");
    bytes = initial;
    bytes.at(target->il_offset + body.code.front().il) = 0x16;
    reject([&] { test(bytes); }, "inconsistent out and result");

    // Move the MemberRef to another row, then update both actual callsites.
    // The unused destination does not participate in the tested closure.
    bytes = initial;
    const auto other = t.count(10);
    check(member < other, "missing spare MemberRef");
    const auto from = t.offset(10, member, 0);
    const auto width = t.offset(10, member + 1, 0) - from;
    const auto to = t.offset(10, other, 0);
    for (size_t i = 0; i < width; ++i) bytes.at(to + i) = initial.at(from + i);
    for (const auto& ins : body.code) {
        if (ins.op == 0x6f) write_token(bytes, target->il_offset + ins.il + 1, 0x0a000000u | other);
    }
    check(test(bytes), "relocated MemberRef rejected");
    std::cout << "PASS relocated MemberRef\n";
}

void exercise(const Module& linq, const Module& core, uint8_t tag) {
    auto call = site(linq);
    call.scope.method = {tag, tag};
    const LinkedTrySpan plan(linq, core, call.caller, call.operand, call.scope);
    check(plan.target().name == "TryGetSpan", "wrong target");
    uint32_t fuel = 100;
    reject([&] { plan.run(static_cast<SpanSource>(0xffu), fuel, [](SpanSource) {}); }, "invalid source");
    reject([&] { plan.run(SpanSource::List, fuel, {}); }, "missing borrow");
    check(fuel == 100, "invalid input consumed fuel");
    struct Abort {};
    try {
        plan.run(SpanSource::List, fuel, [](SpanSource) { throw Abort{}; });
        check(false, "ignored borrow exception");
    } catch (const Abort&) {}
    int touched = 0;
    try {
        plan.run(SpanSource::Array, fuel, [&](SpanSource) { ++touched; },
                 [](const Instruction&, const Method&) { throw Abort{}; });
        check(false, "ignored audit exception");
    } catch (const Abort&) {}
    check(!touched && fuel && fuel < 100, "unexpected callback effects");
    for (auto source : {SpanSource::List, SpanSource::Array, SpanSource::Other}) {
        uint64_t budget = 100;
        int borrows = 0, calls = 0;
        const auto borrow = [&](SpanSource owner) {
            check(owner == source, "wrong owner");
            ++borrows;
        };
        const auto audit = [&](const Instruction& ins, const Method& service) {
            check(ins.operand && ins.il < plan.target().il_size &&
                  &core.image.methods.at((service.token & 0xffffffu) - 1) == &service, "wrong audit origin");
            ++calls;
        };
        const bool value = plan.run(source, budget, borrow, audit);
        check(value == (source != SpanSource::Other) && borrows == static_cast<int>(value), "wrong result");
        const int expected = source == SpanSource::List ? 9 : source == SpanSource::Array ? 5 : 6;
        check(calls == expected, "wrong service count");
        const auto cost = static_cast<uint32_t>(100 - budget);
        std::cout << "source=" << static_cast<int>(source) << " calls=" << calls << " steps=" << cost << '\n';
        for (uint32_t i = 0; i < cost; ++i) {
            uint32_t remaining = i;
            try {
                plan.run(source, remaining, borrow);
                check(false, "missing budget failure");
            } catch (const ir::Error& error) {
                check(error.status == 7 && !remaining, "budget underflow");
            }
        }
        uint32_t exact = cost;
        check(plan.run(source, exact, borrow) == value && !exact, "exact budget recovery");
    }
}
}  // namespace

int main(int argc, char** argv) try {
    check(argc == 3, "expected System.Linq.dll and System.Private.CoreLib.dll");
    const auto linq = image(argv[1]), core = image(argv[2]);
    const Module l(linq), c(core);
    exercise(l, c, 8);
    exercise(l, c, 10);
    mutations(l, c);
    std::cout << "PASS linked TryGetSpan\n";
    return 0;
} catch (const metadata::ParseError& e) {
    std::cerr << e.status << " at " << e.offset << " " << e.reason << '\n';
    return 1;
} catch (const ir::Error& e) {
    std::cerr << e.status << " at " << e.il_offset << " " << e.reason << '\n';
    return 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
