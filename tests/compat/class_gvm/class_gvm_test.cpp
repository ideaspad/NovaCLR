#include "novaclr.h"
#include "vm/typed/dispatch.h"
#include "vm/typed/generic_virtual.h"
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

void check_call(uint64_t context, uint64_t assembly, std::istream& rows, const char* owner) {
    std::string name;
    int32_t input, expected;
    CHECK(rows >> name >> input >> expected);
    uint64_t method = 0;
    CHECK(novaclr_resolve(context, assembly, owner, name.c_str(), "i32(i32)", &method) == 0);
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
    try {
        typed::virtual_targets(module, method);
        throw std::runtime_error("open generic slot accepted as ordinary virtual");
    } catch (const metadata::ParseError& error) {
        CHECK(error.status == 5);
    }
    const auto targets = typed::generic_virtual_targets(module, method);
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
        typed::generic_virtual_targets(invalid, slot);
    } catch (const metadata::ParseError& error) {
        CHECK(error.status == status && error.offset < bytes.size() && error.reason && *error.reason);
        return;
    }
    throw std::runtime_error("invalid generic virtual slot accepted");
}

void check_forwarding(const typed::Module& module, const std::string& name, bool face = false) {
    for (const auto& method : module.image.methods) {
        if (method.type != (face ? "InterfaceCases" : "VirtualCases") || method.name != name) continue;
        auto plan = typed::compile(module.image, method);
        uint32_t key = 0;
        for (const auto& entry : plan.methods) {
            const auto& caller = entry.second;
            if (caller.method->name != (face ? "Pass" : "Forward")) continue;
            for (const auto& ins : caller.code) {
                if (ins.op != 0x6f) continue;
                const auto& call = plan.calls.at(ins.operand);
                CHECK(typed::valid_virtual_instantiation(module, plan, caller, ins, call));
                if (!key) {
                    key = ins.operand;
                    continue;
                }
                CHECK(ins.operand != key && plan.calls.at(key).id == call.id);
                // The same !!0 source token must not share bodies across
                // distinct instantiations, even for I2 and U2 on an I4 stack.
                auto& targets = plan.overrides.at(ins.operand);
                auto& first = *targets.begin();
                const auto other = plan.overrides.at(key).at(first.first);
                CHECK(first.second != other);
                first.second = other;
                CHECK(!typed::valid_virtual_instantiation(module, plan, caller, ins, call));
                try {
                    typed::verify(module, plan, caller);
                } catch (const novaclr::ir::Error& error) {
                    CHECK(error.status == 3);
                    return;
                }
                throw std::runtime_error("substituted generic target accepted");
            }
        }
    }
    throw std::runtime_error("missing forwarding calls");
}

void check_interface_slots(const typed::Module& module) {
    const auto& tables = module.tables;
    const auto& methods = module.image.methods;
    uint32_t signed_row = 0, unsigned_row = 0, default_slot = 0;
    for (uint32_t row = 1; row <= tables.count(25); ++row) {
        const auto decl = tables.get(25, row, 2);
        CHECK(!(decl & 1u));
        const auto& slot = methods.at((decl >> 1) - 1);
        if (slot.type == "IDefault") default_slot = slot.token;
        if (slot.type != "IView" || slot.name != "Read") continue;
        const auto last = module.image.bytes.at(slot.signature_offset + slot.signature_size - 1);
        if (last == 8) signed_row = row;
        if (last == 9) unsigned_row = row;
    }
    CHECK(signed_row && unsigned_row && default_slot);
    const auto signed_slot = 0x06000000u | (tables.get(25, signed_row, 2) >> 1);
    const auto signed_body = tables.get(25, signed_row, 1);
    const auto unsigned_body = tables.get(25, unsigned_row, 1);
    CHECK(!(signed_body & 1u) && !(unsigned_body & 1u) && signed_body != unsigned_body);
    CHECK(tables.offset(25, signed_row, 2) - tables.offset(25, signed_row, 1) == 2);
    // Both overloads use I4 after stack projection. A MethodImpl still
    // requires the exact declaration signature, including signedness.
    reject(module, signed_slot, tables.offset(25, signed_row, 1), unsigned_body, 3);
    reject(module, signed_slot, tables.offset(25, unsigned_row, 2), tables.get(25, signed_row, 2), 3);

    size_t changed = 0;
    for (uint32_t row = 1; row <= tables.count(42); ++row) {
        const auto owner = tables.get(42, row, 2);
        if (!(owner & 1u)) continue;
        const auto& body = methods.at((owner >> 1) - 1);
        const bool explicit_slot = (owner >> 1) == (signed_body >> 1);
        if (!explicit_slot && body.type != "ConcreteReader" && body.type != "ISpecific") continue;
        const auto flags = tables.get(42, row, 1);
        CHECK(flags & 0x10u);
        reject(module, explicit_slot ? signed_slot : default_slot,
               tables.offset(42, row, 1), flags & ~0x10u, 3);
        ++changed;
    }
    CHECK(changed == 3);
}

void check_rejections(uint64_t context, const typed::Module& module, std::istream& rows) {
    uint32_t spec, slot;
    int32_t recovery;
    CHECK(rows >> spec >> slot >> recovery);
    CHECK((slot >> 24) == 6 && (spec >> 24) == 43);
    const auto& tables = module.tables;
    const auto& base = module.image.methods.at((slot & 0xffffffu) - 1);
    CHECK(base.type == "Root" && base.name == "Read" && !(base.flags & 0x20u));
    reject(module, slot, tables.offset(6, slot & 0xffffffu, 2), base.flags | 0x20u, 3);

    size_t changed = 0;
    for (const auto& method : module.image.methods) {
        if ((method.type != "Middle" && method.type != "Required") || method.name != "Read") continue;
        const auto owner = ((method.token & 0xffffffu) << 1) | 1;
        for (uint32_t row = 1; row <= tables.count(42); ++row) {
            if (tables.get(42, row, 2) != owner) continue;
            const auto flags = tables.get(42, row, 1);
            CHECK(flags & 0x10u);
            reject(module, slot, tables.offset(42, row, 1), flags & ~0x10u, 3);
            ++changed;
        }
    }
    CHECK(changed == 2);

    auto bytes = module.image.bytes;
    const auto blob = tables.blob(tables.get(43, spec & 0xffffffu, 1));
    CHECK(blob.size == 3 && bytes.at(blob.offset) == 10 &&
          bytes.at(blob.offset + 1) == 1 && bytes.at(blob.offset + 2) == 8);
    bytes.at(blob.offset + 2) = 14; // string fails the struct constraint
    uint64_t assembly = 0, method = 0;
    CHECK(novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &assembly) == 0);
    CHECK(novaclr_resolve(context, assembly, "VirtualCases", "Override", "i32(i32)", &method) == 0);
    int32_t input = 37, output = -123;
    const auto status = novaclr_invoke_i32(context, method, &input, 1, &output);
    uint32_t needed = 0;
    CHECK(novaclr_diagnostic(nullptr, 0, &needed) == 0 && needed);
    std::vector<char> message(needed);
    CHECK(novaclr_diagnostic(message.data(), needed, &needed) == 0);
    CHECK(status == 5 && output == -123);
    CHECK(std::string(message.data()).find("generic special constraint failed") != std::string::npos);
    CHECK(novaclr_resolve(context, assembly, "VirtualCases", "TextOnly", "i32(i32)", &method) == 0);
    CHECK(novaclr_invoke_i32(context, method, &input, 1, &output) == 0 && output == recovery);
}

void check_fault(uint64_t context, const char* dll, std::istream& rows) {
    uint32_t slot, receiver;
    int32_t input, caught, normal;
    std::string expected;
    CHECK(rows >> slot >> receiver >> input >> expected >> caught >> normal);
    std::ifstream file(dll, std::ios::binary);
    CHECK(file);
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    CHECK(!bytes.empty() && bytes.size() <= UINT32_MAX);
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    const typed::Module module(image);
    const auto targets = typed::generic_virtual_targets(module, slot);
    const auto* fault = typed::dispatch_fault(targets.at(receiver));
    CHECK(fault && expected == fault);
    uint64_t assembly = 0;
    CHECK(novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &assembly) == 0);
    const auto invoke = [&](const char* name, int32_t& output) {
        uint64_t method = 0;
        CHECK(novaclr_resolve(context, assembly, "InterfaceCases", name, "i32(i32)", &method) == 0);
        return novaclr_invoke_i32(context, method, &input, 1, &output);
    };
    int32_t output = -123;
    CHECK(invoke("SpecificBody", output) == 6 && output == -123);
    uint32_t needed = 0;
    CHECK(novaclr_diagnostic(nullptr, 0, &needed) == 0 && needed);
    std::vector<char> message(needed);
    CHECK(novaclr_diagnostic(message.data(), needed, &needed) == 0);
    const std::string detail(message.data());
    CHECK(detail.find(expected) != std::string::npos && detail.find("IL_0003") != std::string::npos);
    CHECK(invoke("Caught", output) == 0 && output == caught);
    CHECK(invoke("DefaultBody", output) == 0 && output == normal);
}

void compare(uint64_t context, const char* dll, const char* path, char** variants) {
    std::ifstream input(dll, std::ios::binary);
    std::ifstream rows(path);
    CHECK(input && rows);
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    uint64_t assembly = 0;
    CHECK(!bytes.empty() && bytes.size() <= UINT32_MAX);
    CHECK(novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &assembly) == 0);
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    const typed::Module module(image);
    size_t maps = 0, pairs = 0, calls = 0, checks = 0, faults = 0;
    char op;
    while (rows >> op) {
        if (op == 'M' || op == 'F') {
            pairs += check_map(module, rows);
            ++maps;
        } else if (op == 'Y') {
            CHECK(faults < 2);
            check_fault(context, variants[faults++], rows);
        } else if (op == 'X') {
            check_rejections(context, module, rows);
            ++checks;
        } else {
            CHECK(op == 'I' || op == 'J');
            check_call(context, assembly, rows, op == 'I' ? "VirtualCases" : "InterfaceCases");
            ++calls;
        }
    }
    CHECK(rows.eof() && maps == 15 && pairs == 58 && calls == 110 && checks == 1 && faults == 2);
    check_forwarding(module, "TwoTypes");
    check_forwarding(module, "Narrow");
    check_interface_slots(module);
    check_forwarding(module, "SharedSpec", true);
    check_forwarding(module, "NarrowSpec", true);
    std::printf("maps=%zu pairs=%zu calls=%zu faults=%zu\n", maps, pairs, calls, faults);
}
}  // namespace

int main(int argc, char** argv) {
    uint64_t context = 0;
    if (argc != 5 || novaclr_create(NOVACLR_ABI_V1, &context) != 0) return 1;
    bool success = false;
    try {
        compare(context, argv[1], argv[2], argv + 3);
        success = true;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    } catch (const metadata::ParseError& error) {
        std::fprintf(stderr, "status=%d offset=%zu %s\n", error.status, error.offset, error.reason);
    }
    return novaclr_destroy(context) == 0 && success ? 0 : 1;
}
