#include "vm/reflection/catalog.h"

#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <stdexcept>

namespace {

using namespace novaclr::vm::reflection;
namespace md = novaclr::metadata;
using md::ElementType;
using md::TypeNode;

void check(bool ok) {
    if (!ok) {
        throw std::runtime_error("generic reflection invariant failed");
    }
}

std::string type_name(const Catalog& catalog, uint32_t token) {
    const auto& type = catalog.types().at((token & 0xffffff) - 2);
    check(type.token == token);
    return type.full_name;
}

std::string format(const Catalog& catalog, const TypeNode& type) {
    switch (type.kind) {
    case ElementType::Void: return "System.Void";
    case ElementType::I4: return "System.Int32";
    case ElementType::String: return "System.String";
    case ElementType::Object: return "System.Object";
    case ElementType::Class:
    case ElementType::ValueType: return type_name(catalog, type.type_token);
    case ElementType::Var: return "!" + std::to_string(type.variable);
    case ElementType::MethodVar: return "!!" + std::to_string(type.variable);
    case ElementType::ByRef: return format(catalog, type.children.at(0)) + "&";
    case ElementType::SzArray: return format(catalog, type.children.at(0)) + "[]";
    case ElementType::Array:
        check(type.rank > 0);
        return format(catalog, type.children.at(0)) + "[" + std::string(type.rank - 1, ',') + "]";
    case ElementType::GenericInst: {
        std::string result = format(catalog, type.children.at(0)) + "<";
        for (size_t i = 1; i < type.children.size(); ++i) {
            result += (i == 1 ? "" : ",") + format(catalog, type.children[i]);
        }
        return result + ">";
    }
    default: throw std::runtime_error("unhandled test type");
    }
}

std::string describe(const Catalog& catalog, const MethodInfo& method) {
    std::ostringstream s;
    s << method.token << ':' << method.declaring_type << ':' << method.name << ':' << method.attributes
      << ':' << method.is_generic_definition() << ':' << method.contains_generic_parameters()
      << '|' << type_name(catalog, method.declaring_type);
    const auto show = [&](size_t count, const std::vector<TypeNode>& values, const char* prefix) {
        check(values.empty() || count == values.size());
        for (size_t i = 0; i < count; ++i) {
            if (i) {
                s << ',';
            }
            if (values.empty()) {
                s << prefix << i;
            } else {
                s << format(catalog, values[i]);
            }
        }
    };
    if (!method.type_parameters.empty()) {
        s << '<';
        show(method.type_parameters.size(), method.type_arguments, "!");
        s << '>';
    }
    s << '|';
    show(method.method_parameters.size(), method.method_arguments, "!!");
    s << '|';
    if (method.contains_generic_parameters()) {
        bool first = true;
        for (auto group : {&method.type_parameters, &method.method_parameters}) {
            for (const auto& param : *group) {
                s << (first ? "" : ";") << param.token << ':' << param.name << ':' << param.attributes << ':';
                first = false;
                for (size_t i = 0; i < param.constraints.size(); ++i) {
                    s << (i == 0 ? "" : ",") << param.constraints[i];
                }
            }
        }
    }
    const auto parameter = [&](const ParameterInfo& p) {
        s << p.token << ':' << p.name << ':' << p.attributes << ':' << format(catalog, p.type);
    };
    s << '|';
    parameter(method.result);
    s << '|';
    for (size_t i = 0; i < method.parameters.size(); ++i) {
        if (i) {
            s << ';';
        }
        parameter(method.parameters[i]);
    }
    return s.str();
}

std::vector<TypeNode> arguments(std::string text) {
    std::vector<TypeNode> nodes;
    if (text == "-") {
        return nodes;
    }
    std::istringstream list(text);
    while (std::getline(list, text, ',')) {
        auto& type = nodes.emplace_back();
        if (text == "i") {
            type.kind = ElementType::I4;
        } else if (text == "o") {
            type.kind = ElementType::Object;
        } else if (text == "s") {
            type.kind = ElementType::String;
        } else {
            check(text.size() > 1 && (text[0] == 'C' || text[0] == 'V'));
            type.kind = text[0] == 'C' ? ElementType::Class : ElementType::ValueType;
            type.type_token = static_cast<uint32_t>(std::stoul(text.substr(1)));
        }
    }
    return nodes;
}

std::string query(const Catalog& catalog, std::istringstream& input) {
    std::string op, types, methods;
    uint32_t token = 0;
    input >> op >> token;
    if (op == "open") {
        return describe(catalog, catalog.method_info(token));
    }
    input >> types >> methods;
    if (op == "resolve") {
        try {
            return describe(catalog, catalog.resolve_method_spec(token, arguments(types), arguments(methods)));
        } catch (const md::ParseError& error) {
            if (types != "-" || methods != "-" || error.status != 3) {
                throw;
            }
            return "unbound";
        }
    }
    check(op == "make");
    try {
        return describe(catalog, catalog.make_method(token, arguments(types), arguments(methods)));
    } catch (const md::ParseError& error) {
        if (error.status != 5) {
            throw;
        }
        return "rejected";
    }
}

template<class F>
void reject(int status, F action) {
    try {
        action();
    } catch (const md::ParseError& error) {
        check(error.status == status);
        return;
    }
    throw std::runtime_error("invalid method accepted");
}

void negatives(const Catalog& catalog, const md::Image& image) {
    const auto owner = catalog.find_type("Reflected.Holder`1").token;
    const auto open = catalog.find(owner, Kind::Method, Public | Static, "Combine").token;
    const auto hidden = catalog.find(owner, Kind::Method, NonPublic | Instance, "Collect").token;
    check(owner && open && hidden && !catalog.find(owner, Kind::Method, Public | Instance, "Collect").token);
    reject(3, [&] { catalog.method_info(0x06000000); });
    reject(3, [&] { catalog.method_info(owner); });
    reject(3, [&] { catalog.resolve_method_spec(open); });
    reject(3, [&] { catalog.resolve_method_spec(0x2bffffff); });
    reject(5, [&] { catalog.make_method(open, {}, arguments("s,i")); });
    reject(5, [&] { catalog.scalar_method(open); });
    const md::PeView pe(image.bytes);
    const md::Tables tables(pe);
    const auto param = tables.get(6, open & 0xffffff, 5);
    const auto position = tables.offset(8, param + 1, 1);
    check(tables.get(8, param, 1) == 1 && tables.get(8, param + 1, 1) == 2);
    const auto mutate = [&](size_t at, uint8_t value) {
        auto copy = image.bytes;
        check(copy.at(at) != value);
        copy.at(at) = value;
        const auto parsed = md::parse_image(copy.data(), copy.size());
        const Catalog view(parsed);
        try {
            view.method_info(open);
        } catch (const md::ParseError& error) {
            check(error.offset == at);
            throw;
        }
    };
    reject(3, [&] { mutate(position, 1); });
    reject(3, [&] { mutate(position, 5); });
    const auto generic = catalog.method_info(open);
    const auto key = generic.method_parameters.at(0).token;
    reject(3, [&] { mutate(tables.offset(42, key & 0xffffff, 1), 1); });
}

}  // namespace

int main(int argc, char** argv) try {
    check(argc == 3);
    std::ifstream dll(argv[1], std::ios::binary);
    std::ifstream queries(argv[2]);
    check(dll && queries);
    std::vector<uint8_t> bytes(std::istreambuf_iterator<char>(dll), {});
    const auto image = md::parse_image(bytes.data(), bytes.size());
    const Catalog catalog(image);
    negatives(catalog, image);
    std::string text;
    while (std::getline(queries, text)) {
        std::istringstream input(text);
        const auto answer = query(catalog, input);
        check(!input.fail() && input.eof());
        std::cout << text << '\t' << answer << '\n';
    }
    check(queries.eof());
    return 0;
} catch (const md::ParseError& error) {
    std::cerr << error.status << " at " << error.offset << ' ' << error.reason << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
