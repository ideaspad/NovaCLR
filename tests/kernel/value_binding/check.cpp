#include "types/instantiation.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::types;
using Kinds = std::vector<std::uint32_t>;
constexpr auto owner = "ValueBinding.Entry";

void require(bool condition, const char* diagnostic) {
    if (!condition) throw std::runtime_error(diagnostic);
}

template<class Func>
void reject(Error expected, Func function, const char* diagnostic) {
    try {
        function();
    } catch (const Failure& f) {
        if (f.code != expected) throw;
        return;
    }
    throw std::runtime_error(diagnostic);
}

void test(const metadata::CliImage& image) {
    const BindingScope scope({&image});
    InstantiationTable table(scope);
    const auto accept = [&](const char* name, const std::string& signature, const Kinds& expected) {
        Kinds kinds{777};
        const auto token = image.resolve_values(owner, name, signature, &kinds);
        require(kinds == expected && token == image.resolve_values(owner, name, signature), name);
        const auto id = table.entry_values({0, token});
        const auto& method = table.method(id);
        require(id == table.entry({0, token}) && method.parameters.size() + 1 == kinds.size(), name);
        constexpr unsigned elements[] = {0, 8, 10, 12, 13, 28};
        require(table.type(method.result).element == elements[expected[0]], name);
        for (std::size_t i = 0; i < method.parameters.size(); ++i) {
            require(table.type(method.parameters[i]).element == elements[expected[i+1]], name);
        }
        return token;
    };
    const auto refuse = [&](const char* type, const char* name, const std::string& text, Error code) {
        Kinds kinds{777};
        reject(code, [&] { image.resolve_values(type, name, text, &kinds); }, text.c_str());
        require(kinds == Kinds{777}, "Published kinds for a rejected method");
    };
    require(accept("Echo", "i32(i32)", {1,1}) == image.resolve_i32(owner,"Echo","i32(i32)"), "i32");
    accept("Echo","i64(i64)", {2,2});
    accept("Echo","f32(f32)", {3,3});
    accept("Echo","f64(f64)", {4,4});
    accept("Echo","object(object)", {5,5});
    accept("Mix","i64(i64,i32)", {2,2,1});
    accept("Mixed","object(i32,i64,f32,f64,object)", {5,1,2,3,4,5});
    accept("Zero","f64()", {4});
    std::string wide = "object(object";
    for (unsigned i = 1; i < 1023; ++i) wide += ",object";
    accept("Wide",wide + ")", Kinds(1024,5));
    refuse(owner,"Wide",wide + ",object)",Error::LimitExceeded);

    for (const auto* text : {"", "i32", "i32(", "i32)(", "i32(,)", "i32(i32,)", "i32( i32)",
                             "void()", "int()", "object(object[])", "i32(i32i32)", "i32())",
                             "i32(i32,,i32)", "i32() ", "i32(i32)junk", "i32(i32 )", "Object()"}) {
        refuse(owner, "Echo", text, Error::BadArgument);
    }
    refuse(owner,"Echo",std::string("i32(i32)\0",9),Error::BadArgument);
    refuse("","Echo","i32(i32)",Error::BadArgument);
    refuse(owner,"","i32(i32)",Error::BadArgument);
    reject(Error::BadArgument, [&] { image.resolve_i32(owner,"Echo","f64(f64)"); }, "Legacy i32");
    for (const auto* text : {"i64(i32,i64)", "i32(i64,i32)", "i64(i64)", "i64()"}) {
        refuse(owner,"Mix",text,Error::ResolutionFailed);
    }
    for (const auto* name : {"ByRef","Unsigned","Boolean","Open","Vararg","Instance","Private"}) {
        refuse(owner,name,"i32(i32)",Error::ResolutionFailed);
    }
    refuse(owner,"Text","object(object)",Error::ResolutionFailed);
    refuse(owner,"Vector","object(object)",Error::ResolutionFailed);
    refuse("ValueBinding.Hidden","HiddenEntry","i32(i32)",Error::ResolutionFailed);
    refuse("ValueBinding.Generic`1","GenericEntry","i32(i32)",Error::ResolutionFailed);
    refuse("ValueBinding.Entry+Nested","NestedEntry","i32(i32)",Error::ResolutionFailed);
    unsigned direct = 0;
    for (std::uint32_t row = 1; row <= image.tables().rows(6); ++row) {
        const auto token = 0x06000000u | row;
        const auto name = image.method(token).name;
        if (name == "Echo" || name == "Mix" || name == "Mixed" || name == "Zero" || name == "Wide") continue;
        reject(Error::ResolutionFailed, [&] { table.entry_values({0, token}); }, "Direct value entry");
        ++direct;
    }
    require(direct >= 12, "Missing negative fixture methods");
    accept("Echo","object(object)", {5,5});
    std::printf("PASS 5 kinds, exact overloads, 1023 parameters, syntax, legacy, %u direct refusals\n", direct);
}
} // namespace

int main() {
    try {
        std::ifstream in("Entry.dll", std::ios::binary);
        std::vector<std::uint8_t> data(std::istreambuf_iterator<char>{in}, {});
        const metadata::CliImage image({data.data(), static_cast<std::uint32_t>(data.size())});
        test(image);
        return 0;
    } catch (const Failure& f) {
        std::fprintf(stderr, "%u %08x %s\n", static_cast<unsigned>(f.code), f.token, f.reason);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
    }
    return 1;
}
