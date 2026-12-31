#include "loader/framework_input.h"
#include "types/dispatch_map.h"
#include "types/readonly_field.h"
#include "types/signature_modifiers.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace {
using namespace novaclr;
using namespace novaclr::types;

void require(bool test, const char* message) {
    if (!test) throw std::runtime_error(message);
}

struct File {
    std::vector<std::uint8_t> bytes;
    explicit File(const char* file) {
        std::ifstream input(file, std::ios::binary);
        require(static_cast<bool>(input),file);
        bytes.assign(std::istreambuf_iterator<char>{input},{});
    }
    Bytes view() const { return {bytes.data(),static_cast<std::uint32_t>(bytes.size())}; }
};

void check(const BindingScope& scope) {
    InstantiationTable table(scope);
    const auto type = [&](const char* name) {
        return table.bind_type_in(table.module_type(0),scope.find_type(0,"Positions",name).token);
    };
    const auto& file = scope.image(0);
    const auto& rows = file.tables();
    const auto method = [&](TypeId owner, const char* name) {
        for (std::uint32_t row = 1; row <= rows.rows(6); ++row) {
            const auto member = file.method(0x06000000 | row);
            if (member.owner == table.type(owner).definition.token && member.name == name) {
                return table.declared_method(owner,member.token);
            }
        }
        throw std::runtime_error("method missing");
    };
    for (const bool instance : {true,false}) {
        const auto iface = type(instance ? "IReader" : "IPolicy");
        const auto object = type(instance ? "Reader" : "Policy");
        for (const bool reference : {false,true}) {
            const auto name = reference ? "Borrow" : "Sum";
            const auto slot = method(iface,name);
            const auto& declaration = table.method(slot);
            const auto& body = table.method(method(object,name));
            const auto kind = instance ? DispatchKind::Virtual : DispatchKind::StaticInterface;
            const auto selected = resolve_dispatch(table,slot,object,kind);
            const auto& bridge = table.method(selected.method);
            require(selected.explicit_implementation && bridge.owner == object, "missing interface bridge");
            require(declaration.parameters == body.parameters && declaration.parameters == bridge.parameters,
                    "closed parameters differ");
            require(declaration.result == body.result && declaration.result == bridge.result &&
                    declaration.read_only_index == reference && body.read_only_index == reference &&
                    bridge.read_only_index == reference, "return type or permission differs");
            require(same_modifiers(scope,declaration.definition,bridge.definition) &&
                    !same_modifiers(scope,declaration.definition,body.definition), "wrong modifier position");
        }
    }
    const auto fields = table.instance_fields(type("Slots"));
    require(fields.size() == 4, "missing fields");
    for (const auto field : fields) {
        const auto& info = table.field(field);
        const auto name = rows.string(rows.column(info.definition.token,1));
        require(info.value == table.byref(table.primitive(8)), "different byref storage");
        require(static_cast<bool>(info.flags & 0x20) == (name == "Fixed" || name == "Frozen"),
                "wrong reassignment policy");
        require(is_read_only_referent(table,field) == (name == "Readable" || name == "Frozen"),
                "wrong pointee policy");
    }
}
}  // namespace

int main() {
    try {
        const metadata::CliImage input(File("Contracts.dll").view());
        const loader::FrameworkInput core(File("System.Private.CoreLib.dll").view(),"win-x64");
        const loader::FrameworkInput runtime(File("System.Runtime.dll").view(),"win-x64");
        const BindingScope scope({&input,&core.image(),&runtime.image()},{&core,&runtime});
        check(scope);
        std::puts("Four interface targets and four reference fields verified");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr,"%s %08x\n",failure.reason,failure.token);
    } catch (const std::exception& error) {
        std::fprintf(stderr,"%s\n",error.what());
    }
    return 1;
}
