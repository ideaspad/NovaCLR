// .NET 10.0.14 Windows x64. Compare the CoreLib MethodImpl table with the
// constrained bindings in create_map.cs.in. No caller resolution or IL runs.
#include "vm/typed/static_interface_target.h"

#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {
using namespace novaclr::metadata;
namespace typed = novaclr::vm::typed;
using E = ElementType;

void check(bool valid, const char* reason) {
    if (!valid) throw std::runtime_error(reason);
}

template<class Action>
void rejects(int status, Action action) {
    try {
        action();
    } catch (const ParseError& e) {
        if (e.status != status) throw;
        return;
    }
    throw std::runtime_error("unexpected static interface binding");
}

struct Slot {
    uint32_t owner, token, arity, i4, u4, i8;
};

constexpr Slot create{0x02000287, 0x0600327c, 1, 0x060016b0, 0x06002836, 0x06001742};
constexpr Slot zero{0x02000287, 0x0600327a, 1, 0x060016ae, 0x06002834, 0x06001740};
constexpr Slot minimum{0x02000282, 0x06003268, 1, 0x0600169f, 0x06002825, 0x06001731};
constexpr Slot addition{0x02000271, 0x060031f8, 3, 0x0600167f, 0x06002805, 0x06001711};

ClosedMethodSpec closure(const Image& core, Slot slot, E kind) {
    ClosedMethodSpec call{};
    call.target_assembly = core.assembly_identity;
    call.target_mvid = core.mvid;
    call.referenced_type = call.declaring_type = slot.owner;
    call.method_token = slot.token;
    TypeNode actual;
    actual.kind = kind;
    call.declaring_arguments.assign(slot.arity, actual);
    if (slot.token == create.token) {
        actual.kind = E::I4;
        call.arguments.push_back(actual);
    }
    return call;
}

void positive(const typed::Module& core, Slot slot, E kind, uint32_t expected) {
    const auto call = closure(core.image, slot, kind);
    const auto target = typed::static_interface_target(core, call, kind);
    const auto& method = core.image.methods.at((expected & 0xffffffu) - 1);
    check(target.image == &core.image && target.method == &method && method.token == expected &&
          !target.inherited && target.arguments.declaring.empty() && target.arguments.enum_types.empty() &&
          target.arguments.method == std::vector<uint8_t>(call.arguments.size(), 8), "wrong physical closure");
    if (slot.token == create.token) {
        typed::validate_static_interface_constraints(core, method, E::I4);
        rejects(5, [&] { typed::validate_static_interface_constraints(core, method, E::String); });
    }
}

void controls(const typed::Module& core) {
    const auto expected = closure(core.image, create, E::I4);
    auto check_bad = [&](ClosedMethodSpec bad, int status) {
        rejects(status, [&] { typed::static_interface_target(core, bad, E::I4); });
    };
    auto bad = expected;
    bad.target_mvid[0] ^= 1;
    check_bad(bad, 4);
    bad = expected;
    bad.target_assembly += ".Other";
    check_bad(bad, 4);
    bad = expected;
    bad.declaring_module = 1;
    check_bad(bad, 4);
    bad = expected;
    bad.hierarchy.push_back({0, 0x282});
    check_bad(bad, 4);
    bad = expected;
    bad.referenced_type = bad.declaring_type = minimum.owner;
    check_bad(bad, 4);
    bad = expected;
    bad.method_token = create.i4;
    check_bad(bad, 4);
    bad = expected;
    bad.arguments.front().type_token = 0x0200016e;
    check_bad(bad, 5);
    bad = expected;
    bad.arguments.front().kind = E::String;
    check_bad(bad, 5);
    bad = closure(core.image, addition, E::I4);
    bad.declaring_arguments.back().kind = E::U4;
    check_bad(bad, 5);
    rejects(5, [&] { typed::static_interface_target(core, expected, E::U4); });
    const auto copy = core.image.methods.at((create.i4 & 0xffffffu) - 1);
    rejects(4, [&] { typed::validate_static_interface_constraints(core, copy, E::I4); });
    bad = expected;
    bad.arguments.front().kind = E::I8;
    const auto wider = typed::static_interface_target(core, bad, E::I4);
    check(wider.method->token == create.i4 && wider.arguments.method == std::vector<uint8_t>{10},
          "receiver replaced the method argument");
}

// Copy a complete coded index from a different row in the same table. The
// original image stays immutable and no modified implementation is executed.
Image redirect(const typed::Module& core, size_t column, uint32_t source, uint32_t target = create.i4) {
    const auto& t = core.tables;
    uint32_t from = 0, to = 0;
    for (uint32_t row = 1; row <= t.count(25); ++row) {
        const auto body = t.get(25, row, 1);
        if (body == (source & 0xffffffu) * 2) from = row;
        if (body == (target & 0xffffffu) * 2) to = row;
    }
    check(from && to && to < t.count(25), "missing MethodImpl controls");
    const auto begin = t.offset(25, to, column);
    const auto end = column == 1 ? t.offset(25, to, 2) : t.offset(25, to + 1, 0);
    auto bytes = core.image.bytes;
    for (size_t i = 0; i < end - begin; ++i) {
        bytes.at(begin + i) = core.image.bytes.at(t.offset(25, from, column) + i);
    }
    return parse_image(bytes.data(), bytes.size());
}

// Reuse a MethodDef name without touching MemberRef or MethodImpl. An
// overload is legal, but two matching declarations make the open slot
// ambiguous even when we are given one of the two MethodDef tokens.
void declaration_identity(const typed::Module& core) {
    const auto& t = core.tables;
    const auto source = create.token & 0xffffffu;
    const auto next = source + 1;
    check(t.string(t.get(6, next, 3)) == "CreateSaturating" &&
          t.get(6, next, 4) == t.get(6, source, 4), "missing matching open slot");
    for (auto rid : {zero.token & 0xffffffu, next}) {
        auto bytes = core.image.bytes;
        const auto start = t.offset(6, source, 3);
        for (size_t i = 0; i < t.offset(6, source, 4) - start; ++i)
            bytes.at(t.offset(6, rid, 3) + i) = core.image.bytes.at(start + i);
        const auto image = parse_image(bytes.data(), bytes.size());
        const typed::Module changed(image);
        if (rid != next) {
            positive(changed, create, E::I4, create.i4);
            continue;
        }
        for (const auto receiver : {E::I4, E::Char}) {
            const auto call = closure(image, create, receiver);
            rejects(3, [&] { typed::static_interface_target(changed, call, receiver); });
        }
    }
}

void mutations(const typed::Module& core) {
    // Redirect to another same-signature generic method. MethodImpl wins
    // over matching the public method name. A foreign owner must still fail.
    {
        const auto image = redirect(core, 1, 0x060016b2);
        const typed::Module changed(image);
        positive(changed, create, E::I4, 0x060016b2);
    }
    for (const auto source : {create.u4, zero.i4}) {
        const auto image = redirect(core, 1, source);
        const typed::Module changed(image);
        rejects(3, [&] { typed::static_interface_target(changed, closure(image, create, E::I4), E::I4); });
    }
    {
        const auto image = redirect(core, 2, create.u4);
        const typed::Module changed(image);
        rejects(4, [&] { typed::static_interface_target(changed, closure(image, create, E::I4), E::I4); });
    }
    {
        const auto image = redirect(core, 2, create.i4, 0x060016b2);
        const typed::Module changed(image);
        rejects(3, [&] { typed::static_interface_target(changed, closure(image, create, E::I4), E::I4); });
    }
}
}  // namespace

int main(int argc, char** argv) try {
    check(argc == 2, "expected System.Private.CoreLib.dll");
    std::ifstream input(argv[1], std::ios::binary);
    check(input.good(), "missing CoreLib");
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(input), {}};
    const auto image = parse_image(bytes.data(), bytes.size());
    const typed::Module core(image);
    for (const auto slot : {create, zero, minimum, addition}) {
        positive(core, slot, E::I4, slot.i4);
        positive(core, slot, E::U4, slot.u4);
        positive(core, slot, E::I8, slot.i8);
    }
    controls(core);
    mutations(core);
    declaration_identity(core);
    positive(core, create, E::I4, create.i4);
    std::cout << "PASS CoreLib static MethodImpl: 12 mappings, distinct method actuals, identity controls, "
                 "five redirects, overload, duplicate direct/default slots and recovery (metadata only)\n";
    return 0;
} catch (const novaclr::metadata::ParseError& e) {
    std::cerr << e.status << " at " << std::hex << e.offset << " " << e.reason << "\n";
    return 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << "\n";
    return 1;
}
