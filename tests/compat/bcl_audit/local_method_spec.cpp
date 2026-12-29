#include "vm/typed/local_method_spec.h"

#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace {
using namespace novaclr::metadata;
using namespace novaclr::vm::typed;

void check(bool valid, const char* reason) {
    if (!valid) throw std::runtime_error(reason);
}

template<class F>
void rejects(int status, F action) {
    try {
        action();
    } catch (const ParseError& e) {
        if (e.status != status) throw;
        return;
    }
    throw std::runtime_error("incorrect MethodSpec accepted");
}

// Offsets and definitions below belong to the pinned .NET 10.0.14
// System.Linq implementation. No managed body is invoked by this test.
uint32_t operand(const Image& image, const Method& caller, size_t offset) {
    const ByteReader il(image.bytes, {caller.il_offset, caller.il_size});
    const auto pc = caller.il_offset + offset;
    check(il.read8(pc) == 0x28, "expected call");
    return il.read32(pc + 1);
}

void verify(const Module& module, const LinkedTarget& target, uint32_t rid, size_t arity, uint8_t tag = 8) {
    check(target.image == &module.image && target.method == &module.image.methods.at(rid - 1) &&
          !target.inherited && target.arguments.declaring.empty() && target.arguments.enum_types.empty() &&
          target.arguments.method == std::vector<uint8_t>(arity, tag), "wrong closure identity");
}
}  // namespace

int main(int argc, char** argv) try {
    check(argc == 2, "expected path to .NET 10.0.14 System.Linq.dll");
    std::ifstream input(argv[1], std::ios::binary);
    check(input.good(), "missing System.Linq.dll");
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(input), {}};
    const auto image = parse_image(bytes.data(), bytes.size());
    const Module module(image);
    const auto& entry = image.methods.at(0x10c);
    check(entry.type == "System.Linq.Enumerable" && entry.name == "Sum", "wrong entry");
    const auto root = operand(image, entry, 1);
    const auto closed = local_i4_spec(module, entry, root);
    verify(module, closed, 0x112, 2);
    const auto& outer = *closed.method;
    const auto span = operand(image, outer, 0xd);
    const auto helper = operand(image, outer, 0x15);
    verify(module, local_i4_spec(module, outer, span, closed.arguments), 0x62, 1);
    const auto inner = local_i4_spec(module, outer, helper, closed.arguments);
    verify(module, inner, 0x113, 2);
    const auto& body = *inner.method;
    verify(module, local_i4_spec(module, body, operand(image, body, 0x99), inner.arguments), 0x114, 1);

    // Neighboring Int64 overloads and an external MemberRef parent.
    const auto& wide = image.methods.at(0x10d);
    rejects(5, [&] { local_i4_spec(module, wide, operand(image, wide, 1)); });
    rejects(5, [&] { local_i4_spec(module, body, operand(image, body, 0x68), inner.arguments); });
    rejects(5, [&] { local_i4_spec(module, outer, operand(image, outer, 0x3f), closed.arguments); });
    rejects(3, [&] { local_i4_spec(module, entry, outer.token); });
    rejects(3, [&] { local_i4_spec(module, entry, 0x2b000000); });
    rejects(3, [&] { local_i4_spec(module, entry, 0x2bffffff); });
    rejects(5, [&] { local_i4_spec(module, outer, span); });
    rejects(5, [&] { local_i4_spec(module, entry, root, closed.arguments); });
    rejects(5, [&] { local_i4_spec(module, outer, span, {{}, {8}}); });
    rejects(5, [&] { local_i4_spec(module, outer, helper, {{}, {8, 9}}); });
    rejects(5, [&] { local_i4_spec(module, outer, helper, {{8}, {8, 8}}); });
    rejects(5, [&] { local_i4_spec(module, outer, helper, {{}, {8, 8}, {{}, {&image, 0x02000001}}}); });

    // Identical generic definitions, distinct signed instantiations. No
    // implicit width change even if the underlying constraints are satisfied.
    const auto wide_root = operand(image, wide, 1);
    const auto wide_args = local_integer_spec(module, wide, wide_root, ElementType::I8);
    verify(module, wide_args, 0x112, 2, 10);
    const auto wide_span = local_integer_spec(module, outer, span, ElementType::I8, wide_args.arguments);
    verify(module, wide_span, 0x62, 1, 10);
    const auto wide_inner = local_integer_spec(module, outer, helper, ElementType::I8, wide_args.arguments);
    verify(module, wide_inner, 0x113, 2, 10);
    const auto vector = operand(image, body, 0x68);
    verify(module, local_integer_spec(module, body, vector, ElementType::I8, wide_inner.arguments), 0x114, 1, 10);
    rejects(5, [&] { local_integer_spec(module, entry, root, ElementType::I8); });
    rejects(5, [&] { local_integer_spec(module, wide, wide_root, ElementType::U8); });
    rejects(5, [&] { local_integer_spec(module, outer, span, ElementType::I8, {{}, {10, 8}}); });
    rejects(5, [&] { local_integer_spec(module, body, operand(image, body, 0x99), ElementType::I8,
                                         wide_inner.arguments); });

    // Vary only the second argument of the real MethodSpec. UInt32 is
    // constraint-compatible but must not be projected as Int32.
    const auto args = module.tables.blob(module.tables.get(43, root & 0xffffffu, 1));
    check(args.size == 4 && bytes.at(args.offset + 3) == 8, "unexpected root signature");
    bytes.at(args.offset + 3) = 9;
    const auto changed = parse_image(bytes.data(), bytes.size());
    const Module other(changed);
    const auto unsigned_pair = close_method_spec(other.pe, other.tables, root);
    check(unsigned_pair.arguments.at(1).kind == ElementType::U4, "expected legal UInt32 argument");
    rejects(5, [&] { local_i4_spec(other, changed.methods.at(0x10c), root); });
    rejects(3, [&] { local_i4_spec(other, entry, root); });
    verify(module, local_i4_spec(module, entry, root), 0x112, 2);
    std::cout << "PASS local Int32 and Int64 MethodSpec: eight call sites, rejection and recovery (metadata only)\n";
    return 0;
} catch (const novaclr::metadata::ParseError& e) {
    std::cerr << e.status << " at " << e.offset << " " << e.reason << "\n";
    return 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << "\n";
    return 1;
}
