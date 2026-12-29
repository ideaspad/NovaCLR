#include "vm/reflection/catalog.h"

#include "metadata/tables.h"
#include "novaclr.h"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <stdexcept>

namespace {

namespace md = novaclr::metadata;
using namespace novaclr::vm::reflection;

void check(bool success) {
    if (!success) {
        throw std::runtime_error("reflection invariant failed");
    }
}

template<class Action>
void rejected(int status, const Action& action) {
    try {
        action();
    } catch (const md::ParseError& error) {
        check(error.status == status);
        return;
    }
    throw std::runtime_error("reflection accepted invalid input");
}

void negatives(const md::Image& image, const Catalog& catalog) {
    const auto child = catalog.find_type("Sample.Child").token;
    check(child != 0);
    rejected(3, [&] { catalog.members(0x01000001, Kind::Field, Public); });
    rejected(5, [&] { catalog.members(child, Kind::Field, 128); });
    rejected(3, [&] { catalog.scalar_method(child); });
    rejected(5, [&] {
        const auto method = catalog.find(child, Kind::Method, Public | Instance, "Score");
        catalog.scalar_method(method.token);
    });
    const md::PeView pe(image.bytes);
    const md::Tables tables(pe);
    const auto rid = child & 0xffffff;
    // These fixture tables use narrow indexes. Point Extends at the child itself.
    auto copy = image.bytes;
    const auto base = tables.offset(2, rid, 3);
    check(rid < 64 && tables.offset(2, rid, 4) - base == 2);
    copy[base] = static_cast<uint8_t>(rid << 2);
    copy[base + 1] = 0;
    rejected(3, [&] {
        const auto parsed = md::parse_image(copy.data(), copy.size());
        Catalog(parsed).members(child, Kind::Field, Public | Instance);
    });
    // Reassign a property accessor to a method owned by another type.
    const auto link = tables.offset(24, 1, 1);
    const auto target = tables.get(2, rid, 5);
    check(target < 256 && tables.offset(24, 1, 2) - link == 2);
    copy = image.bytes;
    copy[link] = static_cast<uint8_t>(target);
    copy[link + 1] = 0;
    rejected(3, [&] {
        const auto parsed = md::parse_image(copy.data(), copy.size());
        Catalog invalid(parsed);
        (void)invalid;
    });
    // The first property has both accessors. A single method cannot be both.
    check(tables.get(24, 1, 2) == tables.get(24, 2, 2));
    const auto second = tables.offset(24, 2, 1);
    copy = image.bytes;
    copy[second] = copy[link];
    copy[second + 1] = copy[link + 1];
    rejected(3, [&] {
        const auto parsed = md::parse_image(copy.data(), copy.size());
        Catalog invalid(parsed);
        (void)invalid;
    });
}

std::string invoke(const Catalog& catalog, uint64_t context, uint64_t assembly,
                   uint32_t type, const std::string& name, int32_t arg, bool wrong_arity) {
    constexpr auto flags = Public | NonPublic | Static | FlattenHierarchy;
    const auto match = catalog.find_scalar(type, flags, name, "i32(i32)");
    const auto& method = catalog.scalar_method(match.token);
    uint64_t handle = 0;
    check(novaclr_resolve(context, assembly, method.type.c_str(), method.name.c_str(),
                          method.signature.c_str(), &handle) == 0);
    int32_t value = INT32_MIN;
    const auto prefix = std::to_string(method.token) + ":";
    if (wrong_arity) {
        check(novaclr_invoke_i32(context, handle, nullptr, 0, &value) == 2 && value == INT32_MIN);
        return prefix + "rejected";
    }
    const int status = novaclr_invoke_i32(context, handle, &arg, 1, &value);
    if (!status) {
        return prefix + std::to_string(value);
    }
    check(status == 6 && value == INT32_MIN);
    char text[2048] = {};
    uint32_t needed = 0;
    check(novaclr_diagnostic(text, sizeof text, &needed) == 0);
    const std::string diagnostic(text);
    const auto pos = diagnostic.find("System.");
    if (pos == std::string::npos) {
        throw std::runtime_error(diagnostic);
    }
    return prefix + diagnostic.substr(pos, diagnostic.find(' ', pos) - pos);
}

std::string lookup(Match result) {
    return result.ambiguous ? "ambiguous" : std::to_string(result.token);
}

std::string query(const Catalog& catalog, uint64_t context, uint64_t assembly, std::istringstream& line) {
    std::string op, name;
    line >> op;
    std::ostringstream out;
    if (op == "types") {
        for (const auto& type : catalog.types()) {
            if (out.tellp() > 0) {
                out << ',';
            }
            out << type.token << ':' << type.declaring_type << ':' << type.full_name << ':' << type.visible;
        }
        return out.str();
    }
    uint32_t flags = 0;
    if (op == "type") {
        line >> flags >> name;
        return lookup(catalog.find_type(name, flags != 0));
    }
    uint32_t type = 0;
    line >> type;
    if (op == "invoke" || op == "arity") {
        int32_t arg = 0;
        line >> name;
        if (op == "invoke") {
            line >> arg;
        }
        return invoke(catalog, context, assembly, type, name, arg, op == "arity");
    }
    std::string group;
    line >> group >> flags;
    check(group == "Field" || group == "Method" || group == "Property");
    const auto kind = group == "Field" ? Kind::Field : group == "Method" ? Kind::Method : Kind::Property;
    if (op == "find") {
        line >> name;
        return lookup(catalog.find(type, kind, flags, name));
    }
    check(op == "enum");
    auto items = catalog.members(type, kind, flags);
    std::sort(items.begin(), items.end(), [](const auto& a, const auto& b) { return a.token < b.token; });
    for (const auto& member : items) {
        if (out.tellp() > 0) {
            out << ',';
        }
        out << member.token << ':' << member.declaring_type << ':' << member.name << ':'
            << member.getter << ':' << member.setter;
    }
    return out.str();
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
    negatives(image, catalog);
    uint64_t context = 0;
    uint64_t assembly = 0;
    check(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
    check(novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &assembly) == 0);
    std::string text;
    while (std::getline(queries, text)) {
        std::istringstream line(text);
        const auto result = query(catalog, context, assembly, line);
        check(!line.fail() && line.eof());
        std::cout << text << '\t' << result << '\n';
    }
    check(queries.eof() && novaclr_destroy(context) == 0);
    return 0;
} catch (const md::ParseError& error) {
    std::cerr << error.status << " at file offset " << error.offset << ' ' << error.reason << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
