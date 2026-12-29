#include "novaclr.h"
#include "vm/typed/generic.h"

#include <array>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
namespace md = novaclr::metadata;
using namespace novaclr::vm::typed;
using Element = md::ElementType;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)

void check_scalars(const Module& module) {
    const auto native = sizeof(void*) == 4 ? Kind::I32 : Kind::I64;
    struct Scalar {
        Element element;
        Type identity;
    };
    const Scalar expected[]{
        {Element::Boolean, {Kind::I32, 2}}, {Element::Char, {Kind::I32, 3}},
        {Element::I1, {Kind::I32, 4}}, {Element::U1, {Kind::I32, 5}},
        {Element::I2, {Kind::I32, 6}}, {Element::U2, {Kind::I32, 7}},
        {Element::I4, {Kind::I32}}, {Element::U4, {Kind::I32, 9}},
        {Element::I8, {Kind::I64}}, {Element::U8, {Kind::I64, 11}},
        {Element::R4, {Kind::F32}}, {Element::R8, {Kind::F64}},
        {Element::NativeInt, {native, 24}}, {Element::NativeUInt, {native, 25}}
    };
    for (const auto& item : expected) {
        const auto node = generic_argument_node(module, item.identity);
        CHECK(node.kind == item.element && !node.type_token && node.children.empty());
        CHECK(generic_argument_type(module, node) == item.identity);
    }
    const auto wrong = native == Kind::I64 ? Kind::I32 : Kind::I64;
    for (const auto invalid : {Type{Kind::I32, 8}, Type{Kind::I64, 9}, Type{Kind::I32, 11},
                               Type{Kind::F64, 2}, Type{wrong, 24}, Type{wrong, 25}}) {
        try {
            generic_argument_node(module, invalid);
            throw std::runtime_error("accepted noncanonical scalar identity");
        } catch (const md::ParseError& error) {
            CHECK(error.status == 5);
        }
    }
}

void check_storage(const Module& module) {
    unsigned checked = 0, relay_orders = 0;
    uint32_t select = 0;
    for (uint32_t row = 1; row <= module.tables.count(43); ++row) {
        const auto target = module.tables.get(43, row, 0);
        if ((target & 1u) && module.tables.string(module.tables.get(10, target >> 1, 1)) == "Select") {
            CHECK(!select);
            select = 0x2b000000u | row;
        }
    }
    CHECK(select);
    for (uint32_t row = 1; row <= module.tables.count(43); ++row) {
        const auto target = module.tables.get(43, row, 0);
        if (target & 1u) continue; // Open Cell<B>.Select<A> is checked through Relay.
        const auto& name = module.image.methods.at((target >> 1) - 1).name;
        const auto token = 0x2b000000u | row;
        const auto raw = md::read_method_spec(module.pe, module.tables, token);
        const auto closed = close_method(module, token);
        if (name == "Relay") {
            CHECK(raw.arguments.size() == 2 && closed.arguments.size() == 2);
            const auto a = static_cast<uint8_t>(raw.arguments[0].kind);
            const auto b = static_cast<uint8_t>(raw.arguments[1].kind);
            CHECK((a == 4 && b == 5) || (a == 5 && b == 4));
            CHECK((closed.storage == std::vector<uint8_t>{a, a, b}));
            const auto nested = close_method(module, select, closed.arguments, closed.declaring_arguments);
            CHECK(nested.declaring_arguments == std::vector<Type>{closed.arguments[1]});
            CHECK(nested.arguments == std::vector<Type>{closed.arguments[0]});
            CHECK((nested.storage == std::vector<uint8_t>{a, b, a}));
            relay_orders |= a == 4 ? 1u : 2u;
            continue;
        }
        CHECK(raw.arguments.size() == 1 && closed.arguments.size() == 1);
        const auto type = closed.arguments.front();
        const auto tag = static_cast<uint8_t>(raw.arguments.front().kind);
        CHECK(generic_argument_node(module, type).kind == raw.arguments.front().kind);
        const auto& sig = closed.signature;
        const Type stack{type.kind};
        CHECK(sig.result == stack);
        CHECK(sig.parameters.size() == (name == "Store" ? 2u : 1u));
        const bool input = name == "Enter" || name == "Store" || name == "Identity";
        const bool result = name == "Return" || name == "Identity";
        CHECK(sig.parameters[0] == (input && tag == 2 ? type : stack));
        if (name == "Store") CHECK(sig.parameters[1] == Type{Kind::I32});
        if (name == "Local") CHECK(closed.locals.size() == 1 && closed.locals[0] == type);
        std::vector<uint8_t> expected;
        if (tag >= 2 && tag <= 7 && (input || result)) {
            expected.resize(1 + sig.parameters.size());
            if (result) expected[0] = tag;
            if (input) expected[1] = tag;
        }
        CHECK(closed.storage == expected);
        ++checked;
    }
    CHECK(checked == 46 && relay_orders == 3);
}

constexpr size_t rows = 15;
constexpr int32_t sentinel = 0x27476832;
using Samples = std::array<int32_t, rows>;

void success(int32_t status) {
    if (!status) return;
    char message[1024]{};
    uint32_t needed = 0;
    (void)novaclr_diagnostic(message, sizeof message, &needed);
    throw std::runtime_error(std::to_string(status) + " " + message);
}

std::vector<uint8_t> read_image(const char* path) {
    std::ifstream dll(path, std::ios::binary);
    CHECK(dll);
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(dll), std::istreambuf_iterator<char>()};
    CHECK(!bytes.empty() && bytes.size() <= UINT32_MAX);
    return bytes;
}

void check_bases(const Module& module, bool expected, bool direct = false) {
    unsigned found = 0;
    for (uint32_t row = 2; row <= module.tables.count(2); ++row) {
        const auto name = module.tables.string(module.tables.get(2, row, 1));
        const auto& info = module.classes.at(0x02000000u | row);
        CHECK(!allowed_instance(module, 0x02000000u | row));
        if (direct) {
            CHECK((info.base >> 24) == 1);
            const auto scope = module.tables.get(1, info.base & 0xffffffu, 0);
            CHECK((scope & 3u) == 2);
            CHECK(module.tables.string(module.tables.get(35, scope >> 2, 6)) == "System.Private.CoreLib");
            CHECK(module.tables.get(35, scope >> 2, 4) == (name == "StorageCases" ? 1u : 0u));
        }
        if (name == "StorageCases") {
            CHECK(info.extends_object == expected && info.instance_supported == expected);
            found |= 1;
        } else if (name == "Cell`1") {
            CHECK(info.extends_object == expected && info.generic && !info.instance_supported);
            found |= 2;
        }
    }
    CHECK(found == 3);
}

uint64_t denied_method(uint64_t context, const char* path) {
    const auto bytes = read_image(path);
    const auto image = md::parse_image(bytes.data(), bytes.size());
    check_bases(Module(image), false);
    uint64_t assembly = 0, method = 0;
    success(novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &assembly));
    success(novaclr_resolve(context, assembly, "StorageCases", "IdentityInt64", "i32(i32)", &method));
    return method;
}

void reject(uint64_t context, uint64_t method) {
    const int32_t args[]{-1, 37};
    int32_t output[]{sentinel, sentinel, sentinel};
    CHECK(novaclr_invoke_i32(context, method, args, 1, output) == 5);
    for (auto item : output) CHECK(item == sentinel);
    CHECK(novaclr_invoke_i32_batch(context, method, args, 1, 2, output) == 5);
    for (auto item : output) CHECK(item == sentinel);
}

void compare(uint64_t context, uint64_t assembly, const std::string& name,
             const Samples& inputs, const Samples& expected) {
    uint64_t method = 0;
    success(novaclr_resolve(context, assembly, "StorageCases", name.c_str(), "i32(i32)", &method));
    for (size_t i = 0; i < rows; ++i) {
        int32_t output[2]{sentinel, sentinel};
        success(novaclr_invoke_i32(context, method, &inputs[i], 1, output));
        if (output[0] != expected[i]) {
            throw std::runtime_error("input " + std::to_string(inputs[i]) + " expected " +
                std::to_string(expected[i]) + " actual " + std::to_string(output[0]));
        }
        CHECK(output[1] == sentinel);
    }
    std::array<int32_t, rows + 1> batch{};
    batch.fill(sentinel);
    success(novaclr_invoke_i32_batch(context, method, inputs.data(), 1, rows, batch.data()));
    CHECK(batch.back() == sentinel);
    for (size_t i = 0; i < rows; ++i) CHECK(batch[i] == expected[i]);
}
}  // namespace

int main(int argc, char** argv) try {
    CHECK((argc == 3 || argc == 10) && novaclr_abi_version() == NOVACLR_ABI_V1);
    std::ifstream cases(argv[2]);
    CHECK(cases);
    const auto bytes = read_image(argv[1]);
    const auto image = md::parse_image(bytes.data(), bytes.size());
    const Module module(image);
    check_bases(module, true, argc > 3);
    check_scalars(module);
    check_storage(module);

    uint64_t context = 0, assembly = 0;
    success(novaclr_create(NOVACLR_ABI_V1, &context));
    size_t count = 0, passed = 0;
    std::vector<uint64_t> denied;
    try {
        for (int i = 3; i < argc; ++i) {
            try {
                denied.push_back(denied_method(context, argv[i]));
                reject(context, denied.back());
            } catch (...) {
                std::cerr << "denial failed for " << argv[i] << '\n';
                throw;
            }
        }
        success(novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &assembly));
        std::string name;
        while (cases >> name) {
            Samples inputs{}, expected{};
            for (size_t i = 0; i < rows; ++i) CHECK(cases >> inputs[i] >> expected[i]);
            ++count;
            try {
                compare(context, assembly, name, inputs, expected);
                ++passed;
            } catch (const std::exception& error) {
                std::cerr << name << " " << error.what() << '\n';
            }
        }
        CHECK(cases.eof());
        // A successful call must not make a rejected owner usable, and a
        // repeated rejection must not poison a valid method in this context.
        if (!denied.empty()) {
            for (auto method : denied) reject(context, method);
            uint64_t valid = 0;
            success(novaclr_resolve(context, assembly, "StorageCases", "IdentityInt64", "i32(i32)", &valid));
            int32_t input = 37, output = sentinel;
            success(novaclr_invoke_i32(context, valid, &input, 1, &output));
            CHECK(output == input);
        }
    } catch (...) {
        (void)novaclr_destroy(context);
        throw;
    }
    success(novaclr_destroy(context));
    std::cout << "StorageCases methods=" << passed << "/" << count << " single=" << passed * rows
              << " batch=" << passed << '\n';
    if (!denied.empty()) std::cout << "Rejected owners=" << denied.size() << " recovery=1\n";
    CHECK(count == 50 && passed == count);
    return 0;
} catch (const novaclr::metadata::ParseError& error) {
    std::cerr << error.status << " at " << error.offset << ' ' << error.reason << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
