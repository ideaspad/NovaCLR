#include "loader/framework_input.h"
#include "types/delegate_target.h"
#include "types/signature_modifiers.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::types;

struct File {
    std::vector<std::uint8_t> data;
    explicit File(const char* path) {
        std::ifstream input(path, std::ios::binary);
        if (!input) throw std::runtime_error(path);
        data.assign(std::istreambuf_iterator<char>{input}, {});
    }
    Bytes bytes() const { return {data.data(), static_cast<std::uint32_t>(data.size())}; }
};

void require(bool result, const char* message) {
    if (!result) throw std::runtime_error(message);
}

template<class F>
void rejects(Error expected, F action) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected) return;
        throw;
    }
    throw std::runtime_error("unexpected acceptance");
}

Definition lookup(const BindingScope& scope, std::uint32_t image, std::string_view ns,
                  std::string_view owner, std::string_view name = "Invoke") {
    const auto type = scope.find_type(image,ns,owner);
    const auto& file = scope.image(image);
    for (std::uint32_t row = 1; row <= file.tables().rows(6); ++row) {
        const auto info = file.method(0x06000000 | row);
        if (info.owner == type.token && info.name == name) return {image,info.token};
    }
    throw std::runtime_error("missing declaration");
}

void check(const BindingScope& scope) {
    InstantiationTable table(scope);
    const auto method = [&](Definition def) {
        const auto info = scope.image(def.image).method(def.token);
        const auto holder = table.bind_type_in(table.module_type(def.image),info.owner);
        return table.declared_method(holder,def.token);
    };
    const auto find = [&](const char* name) { return lookup(scope,0,"Inputs",name); };
    const auto read = find("Read");
    const auto edit = find("Edit");
    const auto repeat = find("Repeat");
    const auto target = lookup(scope,0,"Inputs","Cases","Scale");
    const auto& signature = table.method(method(read));
    const auto& mutable_signature = table.method(method(edit));
    require(signature.parameters == mutable_signature.parameters, "different storage");
    require(signature.parameters == table.method(method(target)).parameters, "target ABI mismatch");
    require(has_modifiers(scope,read) && !has_modifiers(scope,edit) && !has_modifiers(scope,target),
            "confused Param flags and custom modifiers");
    require(!same_modifiers(scope,read,edit) && !same_modifiers(scope,read,target) &&
            same_modifiers(scope,read,repeat), "declaration identity mismatch");
    require(!same_modifiers(scope,find("First"),find("Second")), "wrong parameter position");
    require(!same_modifiers(scope,find("ReturnCopy"),find("ReturnRef")), "lost return modifier");
    require(table.method(method(find("Signed"))).parameters != signature.parameters,
            "equal width merged different referents");
    const auto shape = delegate_shape(table,signature.owner);
    validate_delegate_target(table,shape,method(target),0,false);
    rejects(Error::Unsupported,[&] {
        validate_delegate_target(table,delegate_shape(table,table.method(method(find("Signed"))).owner),
                                 method(target),0,false);
    });

    auto tree = metadata::parse_signature(scope.image(0).method(read.token).signature,
                                          metadata::SignatureKind::MethodDef);
    auto type = tree.parameters.at(0);
    require(required_input_reference(scope,0,type), "missing required modifier");
    type.modifiers[0].required = false;
    require(!required_input_reference(scope,0,type), "optional mistaken for required");
    type = tree.parameters.at(0);
    type.modifiers.push_back(type.modifiers.front());
    require(!required_input_reference(scope,0,type), "duplicate modifier");
    type = tree.parameters.at(0);
    type.children[0].modifiers.swap(type.modifiers);
    require(!required_input_reference(scope,0,type) &&
            !modifier_detail::same(scope,0,type,0,tree.parameters.front()), "referent confused with BYREF");
    const auto shadow = lookup(scope,1,"Shadow","Read");
    const auto fake = metadata::parse_signature(scope.image(1).method(shadow.token).signature,
                                                metadata::SignatureKind::MethodDef);
    require(fake.parameters.front().modifiers.size() == 1 &&
            scope.type(1,fake.parameters.front().modifiers.front().token).image == 1,
            "shadow marker fixture did not bind locally");
    require(!same_modifiers(scope,read,shadow), "marker resolved by name");
    rejects(Error::Unsupported,[&] { method(shadow); });

    const auto& refs = scope.image(2).tables();
    for (std::uint32_t row = 1; row <= refs.rows(10); ++row) {
        const auto ref = 0x0a000000 | row;
        if (refs.string(refs.column(ref,1)) != "Read") continue;
        const auto resolved = scope.method(2,ref);
        require(resolved == lookup(scope,3,"Other","IValue","Read") &&
                same_modifiers(scope,read,resolved), "wrong cross-image declaration");
        return;
    }
    throw std::runtime_error("member reference missing");
}
}  // namespace

int main() {
    try {
        const metadata::CliImage inputs(File("Inputs.dll").bytes());
        const metadata::CliImage shadow(File("Shadow.dll").bytes());
        const metadata::CliImage consumer(File("Consumer.dll").bytes());
        const metadata::CliImage library(File("Library.dll").bytes());
        const metadata::CliImage changed(File("changed/Library.dll").bytes());
        const loader::FrameworkInput core(File("System.Private.CoreLib.dll").bytes(),"win-x64");
        const loader::FrameworkInput runtime(File("System.Runtime.dll").bytes(),"win-x64");
        const auto test = [&](const metadata::CliImage& assembly) {
            BindingScope scope({&inputs,&shadow,&consumer,&assembly,&core.image(),&runtime.image()},
                               {&core,&runtime});
            check(scope);
        };
        test(library);
        rejects(Error::ResolutionFailed,[&] { test(changed); });
        std::puts("modifier declarations and compatibility passed");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr,"%s %08x\n",failure.reason,failure.token);
    } catch (const std::exception& error) {
        std::fprintf(stderr,"%s\n",error.what());
    }
    return 1;
}
