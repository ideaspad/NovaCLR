// C++17. Inputs from static_integer_map.py followed by the matching .NET 10
// runtime and CoreLib. Resolve the real constrained calls without running IL.
#include "vm/typed/linked_method_spec.h"
#include "vm/typed/static_interface_target.h"

#include <array>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {
using namespace novaclr::metadata;
namespace typed = novaclr::vm::typed;
using E = ElementType;

void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

template<class Action>
void rejects(Action action) {
    try {
        action();
    } catch (const ParseError& error) {
        if (error.status != 5) throw;
        return;
    }
    throw std::runtime_error("accepted incorrect self conversion");
}

Image load(const char* file) {
    std::ifstream stream(file, std::ios::binary);
    check(stream.good(), "missing implementation image");
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(stream), {}};
    return parse_image(bytes.data(), bytes.size());
}

struct Call {
    const Method& method;
    uint32_t operand;
};

Call site(const typed::Module& source, std::string_view name) {
    for (const auto& method : source.image.methods) {
        if (method.type != "IntegerMap" || method.name != name) continue;
        typed::Function function;
        function.method = &method;
        typed::decode(source, function);
        uint32_t operand = 0;
        for (const auto& ins : function.code) {
            if (ins.op != 0x28) continue;
            check(!operand && ins.constraint && !ins.tail, "wrong constrained call count");
            const auto spec = read_type_spec(source.pe, source.tables, ins.constraint, {0, 1});
            check(spec.type.kind == E::MethodVar && !spec.type.variable, "expected constrained !!0");
            operand = ins.operand;
        }
        check(operand != 0, "missing call");
        return {method, operand};
    }
    throw std::runtime_error("missing oracle caller");
}

void controls(const typed::Module& core, const typed::LinkedTarget& target, E type) {
    const auto validate = [&](const typed::LinkedTarget& value) {
        typed::validate_same_type_interface_target(core, value, type, "CreateChecked");
    };
    validate(target);
    rejects([&] { typed::validate_same_type_interface_target(core, target, type, "CreateSaturating"); });
    auto bad = target;
    bad.arguments.method.front() ^= 1u;
    rejects([&] { validate(bad); });
    // Construct an internally consistent closure of another type with the
    // same x64 storage width. Only the physical target still belongs to T.
    E alias = static_cast<E>(bad.arguments.method.front());
    if (type == E::Char) alias = E::U2;
    if (type == E::U2) alias = E::Char;
    if (type == E::NativeInt) alias = E::I8;
    if (type == E::NativeUInt) alias = E::U8;
    bad.arguments.method.front() = static_cast<uint8_t>(alias);
    bad.arguments.declaring = alias == E::Char ? bad.arguments.method : std::vector<uint8_t>{};
    rejects([&] { typed::validate_same_type_interface_target(core, bad, alias, "CreateChecked"); });
    bad = target;
    bad.arguments.enum_types = {{&core.image, 0x0200016eu}};
    rejects([&] { validate(bad); });
    bad = target;
    if (bad.arguments.declaring.empty()) bad.arguments.declaring = bad.arguments.method;
    else bad.arguments.declaring.clear();
    rejects([&] { validate(bad); });
    bad = target;
    bad.method = &core.image.methods.at(type == E::I4 ? 0x2835 : 0x16af);
    rejects([&] { validate(bad); });
    bad = target;
    bad.method = &core.image.methods.at(0x327b);
    bad.arguments.declaring = bad.arguments.method;
    if (type != E::Char) rejects([&] { validate(bad); });
    validate(target);
}
}  // namespace

int main(int argc, char** argv) try {
    check(argc == 5, "expected IntegerMap.dll targets.txt System.Runtime.dll System.Private.CoreLib.dll");
    const auto assembly = load(argv[1]), runtime = load(argv[3]), image = load(argv[4]);
    const typed::Module source(assembly), core(image);
    const PeView facade(runtime.bytes);
    const Tables forwarding(facade);
    AssemblyCatalog graph;
    graph.add(source.pe, source.tables, &assembly);
    graph.add(facade, forwarding, &runtime);
    graph.add_view(core.pe, core.tables);
    const std::array<Call, 4> calls{site(source, "Create"), site(source, "Zero"),
                                    site(source, "Minimum"), site(source, "Add")};
    constexpr uint32_t slots[] = {0x0600327c, 0x0600327a, 0x06003268, 0x060031f8};
    std::ifstream reference(argv[2]);
    reference >> std::hex;
    for (uint32_t expected : {3u, 4u, 5u, 6u, 7u, 8u, 9u, 10u, 11u, 24u, 25u}) {
        uint32_t tag = 0, owner = 0;
        check((reference >> tag >> owner) && tag == expected, "wrong reference primitive");
        const auto type = static_cast<E>(tag);
        const typed::LinkedArguments actual{{}, {static_cast<uint8_t>(tag)}};
        for (size_t i = 0; i < calls.size(); ++i) {
            uint32_t physical = 0;
            check(bool(reference >> physical), "missing reference target");
            const auto& call = calls[i];
            const auto decl = typed::linked_method_spec(source, call.method, call.operand, actual, graph);
            check(decl.method_token == slots[i], "wrong closed interface declaration");
            const auto target = typed::static_interface_target(core, decl, type);
            const bool uses_default = type == E::Char && !i;
            const auto none = std::vector<uint8_t>{};
            check(target.image == &image && !target.inherited && target.method->token == physical &&
                  core.owners.at(physical) == (uses_default ? decl.declaring_type : owner) &&
                  target.arguments.enum_types.empty() &&
                  target.arguments.method == (!i ? actual.method : none) &&
                  target.arguments.declaring == (uses_default ? actual.method : none),
                  "wrong physical target or closed arguments");
            if (!i) controls(core, target, type);
        }
        std::cout << "PASS tag " << std::hex << tag << " CreateChecked, Zero, MinValue, CheckedAddition\n";
    }
    reference >> std::ws;
    check(reference.eof(), "extra reference rows");
    std::cout << "PASS 44 static interface mappings including one default, rejection and recovery (metadata only)\n";
    return 0;
} catch (const novaclr::metadata::ParseError& e) {
    std::cerr << e.status << " at " << std::hex << e.offset << " " << e.reason << "\n";
    return 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << "\n";
    return 1;
}
