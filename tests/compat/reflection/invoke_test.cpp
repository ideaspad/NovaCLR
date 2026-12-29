#include "ir/program.h"
#include "vm/reflection/catalog.h"

#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <sstream>
#include <stdexcept>
#include <tuple>

namespace {

using namespace novaclr::vm::reflection;
namespace md = novaclr::metadata;
namespace ir = novaclr::ir;

void check(bool valid) {
    if (!valid) {
        throw std::runtime_error("generic invoke invariant failed");
    }
}

std::vector<md::TypeNode> int_args(unsigned count) {
    check(count <= 2);
    md::TypeNode node;
    node.kind = md::ElementType::I4;
    return std::vector<md::TypeNode>(count, node);
}

template<class Action>
void reject(uint32_t token, int status, Action action, uint32_t il = UINT32_MAX) {
    try {
        action();
    } catch (const ir::Error& error) {
        check(error.status == status && error.token == token);
        check(il == UINT32_MAX || error.il_offset == il);
        return;
    }
    throw std::runtime_error("expected plan or execution failure");
}

void negatives(const Catalog& catalog, const md::Image& image) {
    const auto method = [&](const char* type, const char* name) {
        const auto token = catalog.find_type(type).token;
        const auto entry = catalog.find(token, Kind::Method, DeclaredOnly | Instance | Static |
                                        Public | NonPublic, name);
        check(entry.token && !entry.ambiguous);
        return entry.token;
    };
    const auto integer = int_args(1);
    for (auto name : {"Instance", "Call", "Read", "Handler", "Reference", "ByRef", "Wide", "WideLocal"}) {
        const auto token = method("Calls.Unsupported", name);
        reject(token, 5, [&] { catalog.prepare_generic_i32(token, {}, integer); });
    }
    const auto init = method("Calls.Initialized", "Run");
    reject(init, 5, [&] { catalog.prepare_generic_i32(init, {}, integer); });
    const auto hidden = method("Calls.Scalars", "Hidden");
    auto text = integer;
    text.front().kind = md::ElementType::String;
    reject(hidden, 5, [&] { catalog.prepare_generic_i32(hidden, {}, text); });
    for (auto token : {hidden, method("Calls.Unsupported", "Constraint")}) {
        try {
            catalog.prepare_generic_i32(token, {}, token == hidden ? int_args(0) : integer);
        } catch (const md::ParseError& error) {
            check(error.status == 5);
            continue;
        }
        throw std::runtime_error("missing or invalid generic arguments accepted");
    }
    const auto identity = catalog.prepare_generic_i32(hidden, {}, integer);
    check(identity.invoke({-71}) == -71);
    reject(hidden, 7, [&] { identity.invoke({3}, 1); });
    check(identity.invoke({7}, 2) == 7);
    const auto loop = method("Calls.Scalars", "Tally");
    const auto tally = catalog.prepare_generic_i32(loop, {}, integer);
    reject(loop, 7, [&] { tally.invoke({15}, 20); });
    check(tally.invoke({0}) == 0);

    // Both generic scopes and a !0 local must survive preparation. The
    // verified plan outlives the temporary catalog and is reused after errors.
    const auto pick = method("Calls.Cell`1", "Pick");
    const auto closed = Catalog(image).prepare_generic_i32(pick, integer, integer);
    check(closed.invoke({0, 17, -9}) == 17);
    reject(pick, 2, [&] { closed.invoke({1, 17}); });
    reject(pick, 7, [&] { closed.invoke({7, 17, -9}, 1); });
    check(closed.invoke({1, 17, -9}) == -9);
    check(closed.invoke({2, 17, -9}) == 17);

    const auto& target = image.methods.at((hidden & 0xffffff) - 1);
    auto bytes = image.bytes;
    check(target.il_size == 2 && bytes.at(target.il_offset) == 2);
    bytes.at(target.il_offset) = 0x26; // Pop before pushing the argument.
    const auto parsed = md::parse_image(bytes.data(), bytes.size());
    const Catalog invalid(parsed);
    reject(hidden, 3, [&] { invalid.prepare_generic_i32(hidden, {}, integer); }, 0);
    bytes.at(target.il_offset) = 0x00; // Nop leaves the non-void ret without a value.
    const auto missing_value = md::parse_image(bytes.data(), bytes.size());
    reject(hidden, 3, [&] { Catalog(missing_value).prepare_generic_i32(hidden, {}, integer); }, 1);
    check(identity.invoke({42}) == 42);
}

using Key = std::tuple<uint32_t, unsigned, unsigned>;
using Cache = std::map<Key, GenericCall>;

std::string invoke(const Catalog& catalog, const md::Image& image, Cache& cache, std::string text) {
    std::istringstream query(text);
    std::string op, payload;
    uint32_t token = 0;
    unsigned types = 0, methods = 0;
    query >> op >> token >> types >> methods >> payload;
    check(!query.fail() && query.eof());
    check((op == "def" && token >> 24 == 6) || (op == "spec" && token >> 24 == 43));
    const Key key{token, types, methods};
    auto pos = cache.find(key);
    if (pos == cache.end()) {
        auto bound = catalog.prepare_generic_i32(token, int_args(types), int_args(methods));
        pos = cache.emplace(key, std::move(bound)).first;
    }
    const auto& call = pos->second;
    const auto& method = call.method();
    check(!method.contains_generic_parameters());
    check((method.attributes & 0x10) && (method.token >> 24) == 6);
    std::vector<int32_t> values;
    if (payload != "-") {
        std::istringstream args(payload);
        std::string item;
        while (std::getline(args, item, ',')) {
            values.push_back(std::stoi(item));
        }
    }
    const auto prefix = std::to_string(method.token) + ":";
    try {
        return prefix + std::to_string(call.invoke(values));
    } catch (const ir::Error& error) {
        check(error.token == method.token);
        if (values.size() != method.parameters.size()) {
            check(error.status == 2);
            return prefix + "arity";
        }
        const auto& entry = image.methods.at((method.token & 0xffffff) - 1);
        check(error.status == 6 && error.il_offset < entry.il_size && error.reason);
        const auto opcode = image.bytes.at(entry.il_offset + error.il_offset);
        check(opcode == 0x5b || opcode == 0xd8 || opcode == 0xda);
        return prefix + error.reason;
    }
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
    Cache cache;
    std::string text;
    while (std::getline(queries, text)) {
        const auto answer = invoke(catalog, image, cache, text);
        std::cout << text << '\t' << answer << '\n';
    }
    check(queries.eof() && cache.size() == 20);
    return 0;
} catch (const ir::Error& error) {
    std::cerr << error.status << " method " << error.token << " IL " << error.il_offset << ' '
              << error.reason << '\n';
    return 1;
} catch (const md::ParseError& error) {
    std::cerr << error.status << " at " << error.offset << ' ' << error.reason << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
