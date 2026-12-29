#include "novaclr.h"
#include "vm/typed/dispatch.h"
#include "vm/typed/plan.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
namespace typed = novaclr::vm::typed;
namespace metadata = novaclr::metadata;

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (0)

void check_call(uint64_t context, uint64_t assembly, std::istream& rows) {
    std::string name;
    int32_t input, expected;
    CHECK(rows >> name >> input >> expected);
    uint64_t method = 0;
    CHECK(novaclr_resolve(context, assembly, "FactoryCases", name.c_str(), "i32(i32)", &method) == 0);
    int32_t actual = expected ? 0 : 1;
    const auto status = novaclr_invoke_i32(context, method, &input, 1, &actual);
    if (status != 0 || actual != expected) {
        uint32_t needed = 0;
        CHECK(novaclr_diagnostic(nullptr, 0, &needed) == 0 && needed);
        std::vector<char> message(needed);
        CHECK(novaclr_diagnostic(message.data(), needed, &needed) == 0);
        std::fprintf(stderr, "%s(%d) status=%d expected=%d actual=%d %s\n",
                     name.c_str(), input, status, expected, actual, message.data());
        throw std::runtime_error("virtual call mismatch");
    }
}

size_t check_map(const typed::Module& module, std::istream& rows) {
    uint32_t method, count;
    CHECK(rows >> method >> count);
    const auto targets = typed::virtual_targets(module, method);
    CHECK(targets.size() == count);
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t receiver, expected;
        CHECK(rows >> receiver >> expected);
        if (targets.at(receiver) != expected) {
            std::fprintf(stderr, "slot=%08x receiver=%08x expected=%08x actual=%08x\n",
                         method, receiver, expected, targets.at(receiver));
            throw std::runtime_error("virtual slot mismatch");
        }
    }
    return count;
}

void reject(const typed::Module& module, uint32_t slot, size_t offset, uint32_t value, int32_t status) {
    auto bytes = module.image.bytes;
    CHECK(value <= UINT16_MAX);
    bytes.at(offset) = static_cast<uint8_t>(value);
    bytes.at(offset + 1) = static_cast<uint8_t>(value >> 8);
    const auto changed = metadata::parse_image(bytes.data(), bytes.size());
    const typed::Module invalid(changed);
    try {
        typed::virtual_targets(invalid, slot);
    } catch (const metadata::ParseError& error) {
        CHECK(error.status == status && error.offset < bytes.size() && error.reason && *error.reason);
        return;
    }
    throw std::runtime_error("invalid class MethodImpl accepted");
}

void check_return_contracts(const typed::Module& module) {
    const auto& tables = module.tables;
    const metadata::Method* detail = nullptr;
    const metadata::Method* concrete = nullptr;
    uint32_t root = 0, other = 0, item = 0, face = 0;
    for (const auto& method : module.image.methods) {
        if (method.type == "IFactory") face = module.owners.at(method.token);
        if (method.type == "Item") item = module.owners.at(method.token);
        if (method.name != "Create") continue;
        if (method.type == "Detail") detail = &method;
        if (method.type == "Concrete") concrete = &method;
        const auto argument = module.image.bytes.at(method.signature_offset + method.signature_size - 1);
        if (method.type == "Wide" && argument == 8) root = method.token;
        if (method.type == "Contract" && argument == 9) other = method.token;
    }
    CHECK(detail && concrete && root && other && item && face);
    for (const auto* method : {detail, concrete}) {
        // Replace a subinterface with an unrelated one, or a concrete
        // implementation with its base that lacks the required interface.
        const auto type = (method == detail ? face : item) & 0xffffffu;
        CHECK(type < 32 && method->signature_size == 5);
        CHECK(module.image.bytes.at(method->signature_offset + 2) == 0x12);
        reject(module, root, method->signature_offset + 3, (type << 2) | 0x0800u, 3);
    }

    // The uint overload cannot supply any target for the int slot. Even
    // a broken preserve marker on that overload must not poison this map.
    uint32_t marker = 0, active = 0, blob = 0;
    for (uint32_t row = 1; row <= tables.count(12); ++row) {
        if (tables.get(12, row, 0) == ((other & 0xffffffu) << 5)) marker = row;
        if (tables.get(12, row, 0) == ((detail->token & 0xffffffu) << 5)) active = row;
        const auto payload = tables.get(12, row, 2);
        if (tables.blob(payload).size > 4) blob = payload;
    }
    CHECK(marker && marker < tables.count(12) && active && blob && blob <= UINT16_MAX);
    auto bytes = module.image.bytes;
    const auto offset = tables.offset(12, marker, 2);
    CHECK(tables.offset(12, marker + 1, 0) - offset == 2);
    bytes.at(offset) = static_cast<uint8_t>(blob);
    bytes.at(offset + 1) = static_cast<uint8_t>(blob >> 8);
    const auto altered = metadata::parse_image(bytes.data(), bytes.size());
    const typed::Module isolated(altered);
    CHECK(typed::virtual_targets(isolated, root) == typed::virtual_targets(module, root));
    reject(module, root, tables.offset(12, active, 2), blob, 3);
}

void check_rejections(const typed::Module& module) {
    const auto& tables = module.tables;
    CHECK(tables.count(25) == 10 && tables.count(6) < 2048);
    const auto declaration = tables.get(25, 1, 2);
    const auto implementation = tables.get(25, 1, 1);
    CHECK(!(declaration & 1u) && !(implementation & 1u));
    const auto& base = module.image.methods.at((declaration >> 1) - 1);
    const auto& body = module.image.methods.at((implementation >> 1) - 1);
    CHECK(base.type == "First" && body.type == "Narrow");
    CHECK(!(base.flags & 0x20u) && (body.flags & 0x100u));
    reject(module, base.token, tables.offset(6, declaration >> 1, 2), base.flags | 0x20u, 3);
    reject(module, base.token, tables.offset(6, implementation >> 1, 2), body.flags & ~0x100u, 3);
    reject(module, base.token, tables.offset(25, 1, 1), tables.get(25, 2, 1), 3);

    // The I4/U4 overloads have the same stack projection. Redirecting the
    // declaration must still fail when the raw parameter type changes.
    uint32_t overload = 0, original = 0;
    for (const auto& method : module.image.methods) {
        if (method.type != "Factory" || method.name != "Make" || method.signature_size != 5) continue;
        const auto parameter = module.image.bytes.at(method.signature_offset + 4);
        if (parameter == 9) overload = method.token;
        if (parameter == 8) original = method.token;
    }
    CHECK(overload && original);
    reject(module, overload, tables.offset(25, 1, 2), (overload & 0xffffffu) << 1, 3);

    // A distant MethodDef skips First's intervening override.
    reject(module, original, tables.offset(25, 1, 2), (original & 0xffffffu) << 1, 5);

    // Change the return to the unrelated factory class, retaining I4.
    CHECK(body.signature_size == 5 && module.image.bytes.at(body.signature_offset + 2) == 0x12);
    const auto owner = tables.get(25, 1, 0);
    CHECK(owner < 32);
    reject(module, base.token, body.signature_offset + 3, (owner << 2) | 0x0800u, 3);

    // A new slot by itself is not permission to propagate future overrides.
    uint32_t marker = 0;
    for (uint32_t row = 1; row <= tables.count(12); ++row) {
        if (tables.get(12, row, 0) == ((implementation >> 1) << 5)) {
            CHECK(!marker);
            marker = row;
        }
    }
    CHECK(marker && tables.offset(12, marker, 1) - tables.offset(12, marker, 0) == 2);
    reject(module, base.token, tables.offset(12, marker, 0), (declaration >> 1) << 5, 5);
}

void compare(uint64_t context, const char* dll, const char* path) {
    std::ifstream input(dll, std::ios::binary);
    std::ifstream rows(path);
    CHECK(input && rows);
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    uint64_t assembly = 0;
    CHECK(!bytes.empty() && bytes.size() <= UINT32_MAX);
    CHECK(novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &assembly) == 0);
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    const typed::Module module(image);
    size_t maps = 0, pairs = 0, calls = 0;
    char op;
    while (rows >> op) {
        if (op == 'M') {
            pairs += check_map(module, rows);
            ++maps;
        } else {
            CHECK(op == 'I');
            check_call(context, assembly, rows);
            ++calls;
        }
    }
    CHECK(rows.eof() && maps == 23 && pairs == 125 && calls == 95);
    check_rejections(module);
    check_return_contracts(module);
    std::printf("maps=%zu pairs=%zu calls=%zu\n", maps, pairs, calls);
}
}  // namespace

int main(int argc, char** argv) {
    uint64_t context = 0;
    if (argc != 3 || novaclr_create(NOVACLR_ABI_V1, &context) != 0) return 1;
    bool success = false;
    try {
        compare(context, argv[1], argv[2]);
        success = true;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    } catch (const metadata::ParseError& error) {
        std::fprintf(stderr, "status=%d offset=%zu %s\n", error.status, error.offset, error.reason);
    }
    return novaclr_destroy(context) == 0 && success ? 0 : 1;
}
