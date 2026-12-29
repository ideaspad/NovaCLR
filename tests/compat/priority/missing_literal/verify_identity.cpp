#include "vm/typed/bind_extension.h"
#include "vm/typed/literal_catalog.h"
#include "vm/typed/plan.h"

#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr::vm::typed;

void require(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

// Read the fixture's TypeRef directly from its FIELD signature. Duplicate rows
// for the same enum would not test substitution of a different enum identity.
uint32_t enum_reference(const Module& module, uint32_t member, std::string_view name) {
    const auto& tables = module.tables;
    Shape sig(module, tables.blob(tables.get(10, member & 0xffffffu, 2)));
    uint32_t token = 0;
    LiteralKind kind{};
    require(sig.take({6, 0x11}) && sig.type_ref(token) && sig.end() &&
            literal_owner_name(module, token) == name &&
            literal_enum_kind(module, token, kind) && kind == LiteralKind::Int32Enum,
            "expected a closed Int32 enum reference");
    return token;
}

void reject_id(const Module& module, const Plan& plan, const Function& fn,
               const Instruction& load, uint32_t replacement) {
    auto changed = plan;
    auto& id = changed.calls.at(load.operand).id;
    require(id != replacement, "mutation did not change the binding");
    id = replacement; // Keep the MemberRef, owner, operation and declared result intact.
    try {
        verify(module, changed, fn);
    } catch (const novaclr::ir::Error& e) {
        if (e.status != 3 || e.token != fn.method->token || e.il_offset != load.il ||
            std::string_view(e.reason) != "invalid literal field binding") throw;
        std::cout << fn.method->name << " rejected id 0x" << std::hex << replacement
                  << " at 0x" << e.token << " IL_" << e.il_offset << std::dec << '\n';
        return;
    }
    throw std::runtime_error("verifier accepted a substituted literal identity");
}

uint32_t inspect(const Module& module, std::string_view entry, uint32_t actual = 0) {
    for (const auto& method : module.image.methods) {
        if (method.type != "LoadNames" || method.name != entry) continue;
        const auto plan = compile(module.image, method);
        for (const auto& item : plan.methods) {
            const auto& fn = item.second;
            for (const auto& ins : fn.code) {
                if (ins.op != 0x7e) continue;
                const auto& field = plan.calls.at(ins.operand);
                const auto& t = module.tables;
                const bool boolean = entry == "EnumAsBoolean";
                const bool text = entry == "EnumAsString";
                const Type expected{boolean ? Kind::Boolean : text ? Kind::String : Kind::I32};
                require((ins.operand >> 24) == 10 && field.method == ins.operand &&
                        field.builtin == Builtin::LiteralLoad && field.owner.kind == Kind::LiteralOwner &&
                        literal_owner_name(module, field.owner.token) == "Microsoft.VisualBasic.Constants" &&
                        t.string(t.get(10, ins.operand & 0xffffffu, 1)) == "vbAbort" &&
                        field.signature.result == expected, "unexpected Constants.vbAbort reference");
                verify(module, plan, fn);
                LiteralField resolved;
                const bool exact = resolve_literal_field(module, ins.operand, resolved);
                if (entry == "Exact") {
                    require(exact && !field.id, "exact signature lost its field identity");
                    return enum_reference(module, ins.operand, "Microsoft.VisualBasic.MsgBoxResult");
                }
                require(!exact && actual, "a mismatched signature resolved as an exact field");
                if (boolean || text) {
                    Shape sig(module, t.blob(t.get(10, ins.operand & 0xffffffu, 2)));
                    const uint8_t tag = boolean ? 2 : 14;
                    require(sig.end({6, tag}) && field.id == tag, "wrong primitive reference");
                    reject_id(module, plan, fn, ins, boolean ? 14 : 2);
                } else if (entry == "DifferentEnum") {
                    const auto declared = enum_reference(module, ins.operand, "Microsoft.VisualBasic.MsgBoxStyle");
                    require(field.id == declared, "wrong enum identity before mutation");
                    reject_id(module, plan, fn, ins, actual);
                } else {
                    Shape sig(module, t.blob(t.get(10, ins.operand & 0xffffffu, 2)));
                    require(entry == "Underlying" && sig.end({6, 8}) && field.id == 8,
                            "expected an Int32 reference before mutation");
                    reject_id(module, plan, fn, ins, 9); // UInt32 also occupies an I4 stack slot.
                }
                reject_id(module, plan, fn, ins, 0); // A mismatch cannot become an exact field.
                verify(module, plan, fn);
                return field.id;
            }
        }
        throw std::runtime_error("entry has no reachable ldsfld");
    }
    throw std::runtime_error("missing LoadNames test entry");
}
} // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 2, "usage: verify_identity LoadNames.dll");
        std::ifstream file(argv[1], std::ios::binary);
        require(file.good(), "cannot read LoadNames.dll");
        std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
        const auto image = novaclr::metadata::parse_image(bytes.data(), bytes.size());
        const Module module(image);
        const auto actual = inspect(module, "Exact");
        inspect(module, "DifferentEnum", actual);
        inspect(module, "Underlying", actual);
        inspect(module, "EnumAsBoolean", actual);
        inspect(module, "EnumAsString", actual);
        return 0;
    } catch (const novaclr::ir::Error& e) {
        std::cerr << e.status << " 0x" << std::hex << e.token << " IL_" << e.il_offset << " " << e.reason << '\n';
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
    }
    return 1;
}
