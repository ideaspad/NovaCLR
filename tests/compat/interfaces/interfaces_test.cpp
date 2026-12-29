#include "novaclr.h"
#include "metadata/generic_constraints.h"
#include "vm/typed/enum_bind.h"
#include "vm/typed/dispatch.h"
#include "vm/typed/plan.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

namespace typed = novaclr::vm::typed;
namespace metadata = novaclr::metadata;

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (0)

size_t check_map(const typed::Module& module, std::istream& row) {
    uint32_t method, count;
    CHECK(row >> method >> count);
    std::map<uint32_t, uint32_t> expected;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t receiver, target;
        CHECK(row >> receiver >> target);
        CHECK(expected.emplace(receiver, target).second);
    }
    const auto actual = typed::virtual_targets(module, method);
    for (const auto& pair : expected) {
        const auto found = actual.find(pair.first);
        if (found == actual.end() || found->second != pair.second) {
            std::fprintf(stderr, "slot %08x receiver %08x expected %08x got %08x\n",
                         method, pair.first, pair.second, found == actual.end() ? 0 : found->second);
            throw std::runtime_error("interface map mismatch");
        }
    }
    CHECK(actual.size() == expected.size());
    return count;
}

// Each mutation is applied to a fresh copy. Use table offsets from the
// original DLL, never feed a corrupted image to the reference process.
void reject(const typed::Module& module, size_t offset, uint32_t coded, uint32_t slot) {
    auto bytes = module.image.bytes;
    CHECK(coded <= UINT16_MAX && module.tables.count(6) < 32768 && module.tables.count(10) < 32768);
    bytes.at(offset) = static_cast<uint8_t>(coded);
    bytes.at(offset + 1) = static_cast<uint8_t>(coded >> 8);
    try {
        const auto altered = metadata::parse_image(bytes.data(), bytes.size());
        const typed::Module invalid(altered);
        typed::virtual_targets(invalid, slot);
    } catch (const metadata::ParseError& error) {
        CHECK(error.status == 3 && error.offset < bytes.size() && error.reason && *error.reason);
        return;
    }
    throw std::runtime_error("malformed interface mapping accepted");
}

void reject_duplicate_contract(const typed::Module& module, uint32_t pair, uint32_t member) {
    const auto& tables = module.tables;
    const auto parent = tables.get(10, member & 0xffffffu, 0);
    CHECK((parent & 7u) == 4);
    const uint32_t spec = ((parent >> 3) << 2) | 2u;
    uint32_t first = 0, second = 0;
    for (uint32_t row = 1; row <= tables.count(9); ++row) {
        const auto owner = tables.get(9, row, 0);
        if ((0x02000000u | owner) != pair) continue;
        if (tables.get(9, row, 1) == spec) first = row;
        else second = row;
    }
    CHECK(first && second && spec <= UINT16_MAX && tables.count(27) < 16384);
    // Reuse the other closed slot's body signature. I4 and U4 share a
    // stack shape, but substituting one for the other invalidates MethodImpl.
    uint32_t body = 0, other = 0;
    for (uint32_t row = 1; row <= tables.count(25); ++row) {
        if ((0x02000000u | tables.get(25, row, 0)) != pair) continue;
        const auto declaration = tables.get(25, row, 2);
        const auto target = tables.get(25, row, 1);
        CHECK((declaration & 1u) && !(target & 1u));
        if ((declaration >> 1) == (member & 0xffffffu)) body = target >> 1;
        else other = target >> 1;
    }
    CHECK(body && other);
    const auto signature = tables.get(6, other, 4);
    if (tables.get(6, body, 4) != signature) {
        CHECK(tables.offset(6, body, 5) - tables.offset(6, body, 4) == 2);
        reject(module, tables.offset(6, body, 4), signature, member);
    }
    reject(module, tables.offset(9, second, 1), spec, member);
}

void reject_wrong_receiver(const typed::Module& module, std::istream& row) {
    uint32_t entry, helper, member;
    CHECK(row >> entry >> helper >> member);
    CHECK((entry >> 24) == 6 && (helper >> 24) == 6 && (member >> 24) == 10);
    const auto& body = module.image.methods.at((helper & 0xffffffu) - 1);
    auto bytes = module.image.bytes;
    CHECK(body.il_size == 8 && bytes.at(body.il_offset + 2) == 0x6f);
    // Keep the same I4 stack shape but replace the unsigned call with
    // the signed MemberRef, which only the concrete child implements.
    for (unsigned i = 0; i < 4; ++i) {
        bytes.at(body.il_offset + 3 + i) = static_cast<uint8_t>(member >> (8 * i));
    }
    const auto altered = metadata::parse_image(bytes.data(), bytes.size());
    try {
        typed::compile(altered, altered.methods.at((entry & 0xffffffu) - 1));
    } catch (const novaclr::ir::Error& error) {
        CHECK(error.status == 3 && error.token == helper && error.il_offset == 2);
        CHECK(error.reason && std::string(error.reason) == "invalid closed interface receiver");
        return;
    }
    throw std::runtime_error("child-only closed contract accepted on abstract base");
}

void check_rejections(const typed::Module& module) {
    const auto& tables = module.tables;
    uint32_t first = 0, second = 0, other = 0;
    for (uint32_t row = 1; row <= tables.count(25); ++row) {
        const auto body = tables.get(25, row, 1);
        CHECK((body & 1) == 0);
        const auto& owner = module.image.methods.at((body >> 1) - 1).type;
        if (owner == "Both") {
            if (!first) {
                first = row;
            } else {
                second = row;
            }
        } else if (owner == "Reimplement") {
            other = row;
        }
    }
    CHECK(first && second && other);
    const auto declaration = tables.get(25, first, 2);
    const auto slot = 0x06000000u | (declaration >> 1);
    // Duplicate declaration on the same class and a body from another owner.
    reject(module, tables.offset(25, second, 2), declaration, slot);
    reject(module, tables.offset(25, first, 1), tables.get(25, other, 1), slot);

    // Give the explicit body a two-argument signature while retaining its
    // original owner, virtual flags and declaration token.
    const auto body = tables.get(25, first, 1) >> 1;
    bool exercised = false;
    for (const auto& method : module.image.methods) {
        if (method.type == "IPair" && method.name == "Score") {
            CHECK(method.parameter_count == 2);
            const auto signature = tables.get(6, method.token & 0xffffffu, 4);
            CHECK(tables.offset(6, body, 5) - tables.offset(6, body, 4) == 2);
            reject(module, tables.offset(6, body, 4), signature, slot);
            exercised = true;
        }
    }
    CHECK(exercised);

    // A non-public slot may coexist with a public implementation, but
    // mutating a public override into a protected one is not a new slot.
    const novaclr::metadata::Method* score = nullptr;
    const novaclr::metadata::Method* replacement = nullptr;
    for (const auto& method : module.image.methods) {
        if (method.name != "Score") continue;
        if (method.type == "IScore") score = &method;
        if (method.type == "Override") replacement = &method;
    }
    CHECK(score && replacement && (replacement->flags & 0x107u) == 6);
    reject(module, tables.offset(6, replacement->token & 0xffffffu, 2),
           (replacement->flags & ~7u) | 4u, score->token);
}

void check_call(uint64_t context, uint64_t assembly, const std::string& name, int32_t arg, int32_t expected,
                const char* owner = "InterfaceCases") {
    uint64_t method = 0;
    CHECK(novaclr_resolve(context, assembly, owner, name.c_str(), "i32(i32)", &method) == 0);
    CHECK(method != 0);
    int32_t actual = expected == 0 ? 1 : 0;
    const int32_t status = novaclr_invoke_i32(context, method, &arg, 1, &actual);
    if (status != 0 || actual != expected) {
        uint32_t needed = 0;
        CHECK(novaclr_diagnostic(nullptr, 0, &needed) == 0 && needed > 0);
        std::vector<char> message(needed);
        CHECK(novaclr_diagnostic(message.data(), needed, &needed) == 0);
        std::fprintf(stderr, "%s(%d) status=%d expected=%d actual=%d %s\n",
                     name.c_str(), arg, status, expected, actual, message.data());
        throw std::runtime_error("interface call mismatch");
    }
}

// Mutate a fresh local enum. A U4 backing field has the same width as
// I4 but cannot use its descriptor. A U4 constant on an I4 enum is invalid.
void reject_enum_metadata(const typed::Module& module, uint32_t token, uint64_t context,
                          const std::string& name, uint32_t tag = 8, const char* owner = "RawSlotCases") {
    const auto& tables = module.tables;
    const auto first = tables.get(2, token & 0xffffffu, 4);
    CHECK(tables.string(tables.get(4, first, 1)) == "value__");
    const auto storage = tables.blob(tables.get(4, first, 2));
    CHECK(storage.size == 2 && module.image.bytes.at(storage.offset + 1) == tag);
    if (tag == 8) {
        // The field signature blob may be shared. Inspect only this TypeDef
        // on the mutated copy and never execute this image.
        auto bytes = module.image.bytes;
        bytes.at(storage.offset + 1) = 9;
        const auto image = metadata::parse_image(bytes.data(), bytes.size());
        const typed::Module altered(image);
        CHECK(!typed::enum_type(altered, token));
    }
    uint32_t constant = 0;
    for (uint32_t i = 1; i <= tables.count(11); ++i) {
        if (tables.get(11, i, 1) == ((first + 1) << 2)) constant = i;
    }
    CHECK(constant && tables.get(11, constant, 0) == tag);
    auto bytes = module.image.bytes;
    bytes.at(tables.offset(11, constant, 0)) = static_cast<uint8_t>(tag ^ 1u);
    uint64_t assembly = 0, method = 0;
    CHECK(novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &assembly) == 0);
    CHECK(novaclr_resolve(context, assembly, owner, name.c_str(), "i32(i32)", &method) == 0);
    int32_t input = 42, result = -123;
    CHECK(novaclr_invoke_i32(context, method, &input, 1, &result) == 3 && result == -123);
}

void check_enum_round(const typed::Module& module, uint64_t context, uint64_t assembly,
                      std::istream& row, uint32_t& seen) {
    std::string name;
    uint32_t receiver, token, tag;
    CHECK(row >> name >> receiver >> token >> tag);
    CHECK(tag >= 4 && tag <= 11 && !(seen & (1u << tag)) && (token >> 24) == 2);
    seen |= 1u << tag;
    const auto& tables = module.tables;
    const auto first = tables.get(2, token & 0xffffffu, 4);
    const auto field = tables.blob(tables.get(4, first, 2));
    CHECK(field.size == 2 && module.image.bytes.at(field.offset + 1) == tag);
    uint32_t targets[2]{};
    for (auto& target : targets) {
        uint32_t member, other;
        CHECK(row >> member >> target >> other);
        const auto actual = typed::virtual_targets(module, member);
        CHECK(actual.size() == 1 && actual.at(receiver) == target);
        // Swap just this MethodDef's signature for its opposite-signed peer.
        const auto rid = target & 0xffffffu;
        const auto signature = tables.get(6, other & 0xffffffu, 4);
        CHECK(tables.offset(6, rid, 5) - tables.offset(6, rid, 4) == 2 && signature != tables.get(6, rid, 4));
        reject(module, tables.offset(6, rid, 4), signature, member);
    }
    for (int i = 0; i < 14; ++i) {
        int32_t input, expected;
        CHECK(row >> input >> expected);
        check_call(context, assembly, name, input, expected, "EnumCases");
    }
    const typed::Type declared{tag < 10 ? typed::Kind::I32 : typed::Kind::I64, token};
    const auto result = module.signature(targets[0]);
    const auto argument = module.signature(targets[1]);
    CHECK(result.result == declared && argument.parameters.size() == 1 && argument.parameters.front() == declared);
    if (tag < 8) {
        // The IL may already contain a conversion. Ensure that the actual
        // frame also knows which slot to narrow, excluding the receiver.
        const metadata::Method* entry = nullptr;
        CHECK(metadata::resolve_method(module.image, "EnumCases", name, "i32(i32)", entry) == 0 && entry);
        const auto plan = typed::compile(module.image, *entry);
        const auto& encode = plan.methods.at(targets[0]).storage;
        const auto& decode = plan.methods.at(targets[1]).storage;
        CHECK(encode.size() == 2 && encode[0] == tag && !encode[1]);
        CHECK(decode.size() == 2 && !decode[0] && decode[1] == tag);
    }
    reject_enum_metadata(module, token, context, name, tag, "EnumCases");
}

void check_raw_slot(const typed::Module& module, uint64_t context, uint64_t assembly, std::istream& row) {
    std::string name;
    uint32_t member, receiver, target;
    CHECK(row >> name >> member >> receiver >> target);
    const auto actual = typed::virtual_targets(module, member);
    CHECK(actual.size() == 1 && actual.at(receiver) == target);
    const auto& tables = module.tables;
    const auto rid = target & 0xffffffu;
    CHECK(tables.offset(6, rid, 5) - tables.offset(6, rid, 4) == 2);
    // Change only the implementation signature, preserving the method
    // name, owner and MethodImpl edge. The stack shape is still I4(I4).
    for (int i = 0; i < 2; ++i) {
        uint32_t other;
        CHECK(row >> other);
        const auto signature = tables.get(6, other & 0xffffffu, 4);
        CHECK(signature != tables.get(6, rid, 4));
        reject(module, tables.offset(6, rid, 4), signature, member);
    }
    for (int i = 0; i < 5; ++i) {
        int32_t input, expected;
        CHECK(row >> input >> expected);
        check_call(context, assembly, name, input, expected, "RawSlotCases");
    }
    // Enum arguments must not collapse to a shared Int32 declaration.
    const auto slot = metadata::close_method_spec(module.pe, module.tables, member);
    CHECK(slot.declaring_arguments.size() == 1);
    const auto& argument = slot.declaring_arguments.front();
    if (argument.kind == metadata::ElementType::ValueType) {
        CHECK((argument.type_token >> 24) == 2);
        const auto signature = module.signature(target);
        const typed::Type expected{typed::Kind::I32, argument.type_token};
        CHECK(signature.parameters.size() == 1 && signature.parameters.front() == expected);
        CHECK(typed::enum_type(module, argument.type_token));
        reject_enum_metadata(module, argument.type_token, context, name);
    }
}

std::vector<uint8_t> load(const char* dll, uint64_t context, uint64_t& assembly) {
    std::ifstream input(dll, std::ios::binary);
    CHECK(input);
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    CHECK(!bytes.empty() && bytes.size() <= UINT32_MAX);
    CHECK(novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &assembly) == 0);
    return bytes;
}

void reject_constraint(const typed::Module& module, uint32_t slot, uint32_t receiver, int32_t status) {
    try {
        typed::constrained_target(module, slot, receiver);
    } catch (const metadata::ParseError& error) {
        CHECK(error.status == status && error.offset < module.image.bytes.size());
        return;
    }
    throw std::runtime_error("unexpected constrained target");
}

void check_fault(const char* dll, uint64_t context, std::istream& row) {
    uint64_t assembly = 0, method = 0;
    const auto bytes = load(dll, context, assembly);
    int32_t input, caught, normal;
    std::string name, exception;
    uint32_t slot, receiver;
    CHECK(row >> name >> input >> exception >> caught >> normal >> slot >> receiver);
    if (name == "BoxDerived") {
        const auto image = metadata::parse_image(bytes.data(), bytes.size());
        const typed::Module module(image);
        const auto targets = typed::boxed_targets(module, slot);
        const auto fault = typed::dispatch_fault(targets.at(receiver));
        CHECK(fault && exception == fault);
        CHECK(typed::constrained_target(module, slot, receiver) == targets.at(receiver));
    } else {
        CHECK(name == "Specific");
    }
    CHECK(novaclr_resolve(context, assembly, "InterfaceCases", name.c_str(), "i32(i32)", &method) == 0);
    int32_t result = 7741;
    const auto status = novaclr_invoke_i32(context, method, &input, 1, &result);
    uint32_t needed = 0;
    CHECK(novaclr_diagnostic(nullptr, 0, &needed) == 0 && needed > 0);
    std::vector<char> message(needed);
    CHECK(novaclr_diagnostic(message.data(), needed, &needed) == 0);
    const std::string detail = message.data();
    if (status != 6 || result != 7741 || detail.find(exception) == std::string::npos ||
        detail.find("Read") == std::string::npos || detail.find("IL_0002") == std::string::npos) {
        std::fprintf(stderr, "expected %s at Read IL_0002 got status=%d %s\n",
                     exception.c_str(), status, detail.c_str());
        throw std::runtime_error("default interface fault mismatch");
    }
    check_call(context, assembly, "CatchConflict", input, caught);
    check_call(context, assembly, "Default", input, normal);
}

void check_struct(const typed::Module& module, std::istream& row, bool boxing) {
    uint32_t slot, receiver, expected;
    CHECK(row >> slot >> receiver >> expected);
    const auto target = typed::constrained_target(module, slot, receiver);
    CHECK(target == expected);
    CHECK(module.classes.at(module.owners.at(target)).is_interface == boxing);
    const auto boxed = typed::boxed_targets(module, slot);
    CHECK(boxed.size() == 4 && boxed.at(receiver) == target);
}

void compare(char** files, uint64_t context, size_t& line_number) {
    uint64_t assembly = 0;
    const auto bytes = load(files[0], context, assembly);
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    const typed::Module module(image);
    check_rejections(module);
    std::ifstream file(files[1]);
    CHECK(file);
    std::string line;
    size_t slots = 0, mappings = 0, calls = 0;
    uint32_t enum_tags = 0;
    size_t raw_slots = 0, combined = 0, enum_switches = 0;
    size_t closed_slots = 0, closed_mappings = 0;
    size_t public_slots = 0, public_mappings = 0, hidden = 0, hidden_roots = 0, wrong_receiver = 0;
    size_t faults = 0, constrained = 0, boxing = 0, invalid = 0;
    while (std::getline(file, line)) {
        ++line_number;
        std::istringstream row(line);
        char op;
        CHECK(row >> op);
        if (op == 'Y') {
            check_enum_round(module, context, assembly, row, enum_tags);
        } else if (op == 'R') {
            check_raw_slot(module, context, assembly, row);
            ++raw_slots;
        } else if (op == 'S') {
            int32_t arg, expected;
            CHECK(row >> arg >> expected);
            check_call(context, assembly, "Combined", arg, expected, "RawSlotCases");
            ++combined;
        } else if (op == 'E') {
            int32_t arg, expected;
            CHECK(row >> arg >> expected);
            check_call(context, assembly, "SwitchEnums", arg, expected, "RawSlotCases");
            ++enum_switches;
        } else if (op == 'M') {
            mappings += check_map(module, row);
            ++slots;
        } else if (op == 'G') {
            uint32_t pair, open, member;
            CHECK(row >> pair >> open);
            const auto start = row.tellg();
            CHECK(row >> member);
            reject_duplicate_contract(module, pair, member);
            row.seekg(start);
            closed_mappings += check_map(module, row);
            auto targets = typed::virtual_targets(module, member);
            CHECK(typed::valid_closed_dispatch(module, member, pair, targets));
            CHECK(!typed::valid_closed_dispatch(module, member, module.owners.at(open), targets));
            CHECK(targets.erase(pair) == 1);
            CHECK(!typed::valid_closed_dispatch(module, member, pair, targets));
            ++closed_slots;
            // Without declaring arguments there is no unique slot identity.
            try {
                typed::virtual_targets(module, open);
                throw std::runtime_error("open interface slot accepted");
            } catch (const metadata::ParseError& error) {
                CHECK(error.status == 5);
            }
        } else if (op == 'V') {
            public_mappings += check_map(module, row);
            ++public_slots;
        } else if (op == 'U') {
            reject_wrong_receiver(module, row);
            ++wrong_receiver;
        } else if (op == 'W') {
            uint32_t method, original;
            CHECK(row >> method >> original);
            const auto index = method & 0xffffffu;
            const auto flags = module.image.methods.at(index - 1).flags;
            if (flags & 0x100u) {
                // Without newslot this would reduce public visibility.
                // A final hidden slot must also forbid its own override.
                const auto offset = module.tables.offset(6, index, 2);
                reject(module, offset, flags & ~0x100u, original);
                reject(module, offset, flags | 0x20u, original);
                ++hidden_roots;
            }
            try {
                typed::virtual_targets(module, method);
                throw std::runtime_error("direct protected slot accepted");
            } catch (const metadata::ParseError& error) {
                CHECK(error.status == 5);
            }
            ++hidden;
        } else if (op == 'F') {
            CHECK(faults < 4);
            check_fault(files[2 + faults / 2], context, row);
            ++faults;
        } else if (op == 'X') {
            uint32_t slot, receiver;
            CHECK(row >> slot >> receiver);
            reject_constraint(module, slot, receiver, 3);
            CHECK(typed::boxed_targets(module, slot).empty());
            ++invalid;
        } else if (op == 'B' || op == 'C') {
            check_struct(module, row, op == 'B');
            if (op == 'B') {
                ++boxing;
            } else {
                ++constrained;
            }
        } else {
            CHECK(op == 'I');
            std::string name;
            int32_t arg, expected;
            CHECK(row >> name >> arg >> expected);
            check_call(context, assembly, name, arg, expected);
            ++calls;
        }
        CHECK((row >> std::ws).eof());
    }
    CHECK(enum_tags == 0xff0u); // Each underlying type, tags 4 through 11.
    CHECK(raw_slots == 9 && combined == 5 && enum_switches == 5);
    CHECK(file.eof() && slots == 7 && mappings == 65 && calls == 325);
    CHECK(closed_slots == 4 && closed_mappings == 25);
    CHECK(public_slots == 3 && public_mappings == 22);
    CHECK(hidden == 2 && hidden_roots == 1 && wrong_receiver == 1);
    CHECK(faults == 4 && constrained == 2 && boxing == 2 && invalid == 1);
    std::printf("slots=%zu mappings=%zu calls=%zu faults=%zu constrained=%zu boxing=%zu\n",
                slots, mappings, calls, faults, constrained, boxing);
}

}  // namespace

int main(int argc, char** argv) {
    uint64_t context = 0;
    if (argc != 5 || novaclr_create(NOVACLR_ABI_V1, &context) != 0) {
        return 1;
    }
    size_t line_number = 0;
    bool success = false;
    try {
        compare(argv + 1, context, line_number);
        success = true;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "interfaces row %zu %s\n", line_number, error.what());
    } catch (const metadata::ParseError& error) {
        std::fprintf(stderr, "interfaces row %zu error %d at %zu (%s)\n",
                     line_number, error.status, error.offset, error.reason);
    }
    return novaclr_destroy(context) == 0 && success ? 0 : 1;
}
