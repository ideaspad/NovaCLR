#include "types/dispatch_map.h"

#include "base/kernel.h"
#include "metadata/cli_image.h"

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::types;

void require(bool ok, const char* detail) {
    if (!ok) {
        throw std::runtime_error(detail);
    }
}

template<class Action>
void rejects(Error expected, Action action) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected && failure.token != 0) {
            return;
        }
        throw;
    }
    throw std::runtime_error("expected dispatch rejection");
}

void exercise(const metadata::CliImage& image) {
    const BindingScope scope({&image});
    InstantiationTable instances(scope);
    const auto module = instances.module_type(0);
    const auto type = [&](std::string_view name) {
        return instances.bind_type_in(module, scope.find_type(0, "DispatchCases", name).token);
    };
    const auto method = [&](TypeId owner, std::string_view name, std::uint8_t parameter = 8) {
        const auto& tables = image.tables();
        for (std::uint32_t i = 1; i <= tables.rows(6); ++i) {
            const auto info = image.method(0x06000000 | i);
            if (info.owner == instances.type(owner).definition.token && info.name == name) {
                const auto id = instances.declared_method(owner, info.token);
                const auto& parameters = instances.method(id).parameters;
                if (parameters.size() == 1 && instances.type(parameters[0]).element == parameter) {
                    return id;
                }
            }
        }
        throw std::runtime_error("missing fixture declaration");
    };
    const auto check = [&](MethodId declaration, TypeId receiver, DispatchKind kind,
                           MethodId expected, ReceiverAction action, bool explicit_impl) {
        const auto result = resolve_dispatch(instances, declaration, receiver, kind);
        require(result.method == expected, "wrong implementation");
        require(result.receiver == action, "wrong receiver transformation");
        require(result.explicit_implementation == explicit_impl, "wrong MethodImpl attribution");
    };
    const auto base = type("Base");
    const auto derived = type("Derived");
    const auto last = type("Last");
    const auto counter = type("Counter");
    const auto left = method(type("ILeft"), "Read");
    const auto right = method(type("IRight"), "Read");
    const auto factory = method(type("IFactory"), "Create");
    const auto original = method(base, "Read");
    const auto overridden = method(derived, "Read");
    const auto right_impl = method(base, "DispatchCases.IRight.Read");
    const auto mutate = method(counter, "Read");

    // A newslot hides the name but does not replace Base.Read or ILeft.Read.
    check(original, last, DispatchKind::Virtual, overridden, ReceiverAction::Object, false);
    check(method(type("Hidden"), "Read"), last, DispatchKind::Virtual,
          method(last, "Read"), ReceiverAction::Object, false);
    check(method(type("IInherited"), "Read"), type("Inherited"), DispatchKind::Virtual,
          original, ReceiverAction::Object, false);
    for (int pass = 0; pass < 2; ++pass) {
        check(left, last, DispatchKind::ConstrainedReference, overridden, ReceiverAction::Dereference, false);
        check(right, derived, DispatchKind::Virtual, right_impl, ReceiverAction::Object, true);
        check(left, base, DispatchKind::Virtual, original, ReceiverAction::Object, false);
        check(left, counter, DispatchKind::ConstrainedValue, mutate, ReceiverAction::BorrowValue, false);
        check(left, counter, DispatchKind::BoxedValue, mutate, ReceiverAction::Unbox, false);
        check(factory, counter, DispatchKind::StaticInterface, method(counter, "Create"),
              ReceiverAction::None, true);
    }

    // Both closed interfaces share the same declaration token and slot.
    const auto both = type("Both");
    int seen = 0;
    for (std::uint32_t i = 1; i <= image.tables().rows(27); ++i) {
        const auto owner = instances.bind_type_in(both, 0x1b000000 | i);
        if (instances.type(owner).definition != scope.find_type(0, "DispatchCases", "IValue`1")) {
            continue;
        }
        const auto argument = instances.type(instances.type(owner).arguments.at(0)).element;
        require(argument == 8 || argument == 9, "unexpected closed interface");
        const auto body_name = argument == 8 ? "DispatchCases.IValue<System.Int32>.Read"
                                             : "DispatchCases.IValue<System.UInt32>.Read";
        check(method(owner, "Read", argument), both, DispatchKind::Virtual,
              method(both, body_name, argument), ReceiverAction::Object, true);
        seen |= argument == 8 ? 1 : 2;
    }
    require(seen == 3, "missing exact interface instances");
    const auto default_slot = method(type("IDefault"), "Read");
    const auto diamond = type("Diamond");
    const auto winner = method(diamond, "Read");
    check(default_slot, diamond, DispatchKind::Virtual, winner, ReceiverAction::Object, false);
    rejects(Error::Unsupported, [&] {
        resolve_dispatch(instances, default_slot, type("DefaultOnly"), DispatchKind::Virtual);
    });
    rejects(Error::BadArgument, [&] {
        resolve_dispatch(instances, factory, counter, DispatchKind::Virtual);
    });
    rejects(Error::LimitExceeded, [&] {
        resolve_dispatch(instances, left, derived, DispatchKind::Virtual, 1);
    });
    // Change only the final flag on Base.Read(int). Reopen the image and
    // rebind from definitions. IDs from the first table are not transferable.
    const auto raw = image.file();
    const auto slot = instances.method(original).definition;
    const auto child = instances.method(overridden).definition;
    std::vector<std::uint8_t> changed(raw.data, raw.data + raw.size);
    changed.at(image.tables().file_offset(slot.token, 2)) |= 0x20;
    const metadata::CliImage sealed({changed.data(), raw.size});
    const BindingScope changed_scope({&sealed});
    InstantiationTable changed_instances(changed_scope);
    const auto changed_slot = changed_instances.entry(slot);
    const auto changed_child = changed_instances.method(changed_instances.entry(child)).owner;
    rejects(Error::BadImage, [&] {
        resolve_dispatch(changed_instances, changed_slot, changed_child, DispatchKind::Virtual);
    });
    // Remove the only class implementation by renaming it. Neither default
    // provider in this diamond may win by interface enumeration order.
    const auto winner_def = instances.method(winner).definition;
    const auto default_def = instances.method(default_slot).definition;
    const auto name_at = image.tables().file_offset(winner_def.token, 3);
    const auto other_name = image.tables().column(instances.method(factory).definition.token, 3);
    require(other_name < 65536, "fixture needs a wider string index");
    changed.assign(raw.data, raw.data + raw.size);
    changed.at(name_at) = static_cast<std::uint8_t>(other_name);
    changed.at(name_at + 1) = static_cast<std::uint8_t>(other_name >> 8);
    const metadata::CliImage ambiguous({changed.data(), raw.size});
    const BindingScope ambiguous_scope({&ambiguous});
    InstantiationTable ambiguity(ambiguous_scope);
    const auto abstract_slot = ambiguity.entry(default_def);
    const auto ambiguous_type = ambiguity.method(ambiguity.entry(winner_def)).owner;
    rejects(Error::Unsupported, [&] {
        resolve_dispatch(ambiguity, abstract_slot, ambiguous_type, DispatchKind::Virtual);
    });
    check(left, derived, DispatchKind::Virtual, overridden, ReceiverAction::Object, false);
}

}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 2, "usage: dispatch_test DispatchCases.dll");
        std::ifstream input(argv[1], std::ios::binary);
        require(input.good(), "cannot open fixture");
        const std::vector<std::uint8_t> bytes(std::istreambuf_iterator<char>{input}, {});
        require(bytes.size() <= UINT32_MAX, "oversized fixture");
        exercise(novaclr::metadata::CliImage({bytes.data(), static_cast<std::uint32_t>(bytes.size())}));
        std::puts("Dispatch binding OK");
        return 0;
    } catch (const novaclr::Failure& failure) {
        std::fprintf(stderr, "dispatch failure at token %08x: %s\n", failure.token, failure.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
