// Run via char_byte_tables.py. All reference bytes come from actual delegate calls.
#include "vm/typed/linked_span.h"
#include "vm/typed/linked_bytes.h"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <vector>

using namespace novaclr::vm::typed;
namespace md = novaclr::metadata;

namespace {
using Bytes = std::vector<uint8_t>;

void check(bool ok, const char* what) {
    if (!ok) throw std::runtime_error(what);
}

Bytes read_file(const char* path) {
    std::ifstream input(path, std::ios::binary);
    check(input.good(), "missing input");
    return Bytes((std::istreambuf_iterator<char>(input)), {});
}

uint32_t token(const char* text) {
    char* end = nullptr;
    const auto n = std::strtoul(text, &end, 16);
    check(!*end && n, "bad token");
    return static_cast<uint32_t>(n);
}

void check_reads(const LinkedEdge& field, const Bytes& input) {
    const auto count = static_cast<uint32_t>(input.size());
    uint32_t result = 0;
    for (uint32_t i = 0; i < count; ++i) {
        check(linked_byte_offset(field, count, 0, i, result) && result == i, "offset");
        check(linked_byte_read(field, count, i, 1, result) && result == input[i], "byte read");
        if (i + 1 < count) {
            const auto expected = static_cast<uint32_t>(input[i]) + 256u * input[i + 1];
            check(linked_byte_read(field, count, i, 2, result) && result == expected, "unaligned UInt16");
        }
    }
    result = 0xdeadbeefu;
    check(!linked_byte_offset(field, count, 0, count, result) &&
          !linked_byte_offset(field, count, 1, UINT64_MAX, result) &&
          !linked_byte_offset(field, count, count, 0, result) &&
          !linked_byte_read(field, count - 1, 0, 1, result) &&
          !linked_byte_read(field, count + 1, 0, 2, result) &&
          !linked_byte_read(field, count, count - 1, 2, result) &&
          !linked_byte_read(field, count, UINT32_MAX, 1, result) &&
          !linked_byte_read(field, count, 0, 0, result) &&
          !linked_byte_read(field, count, 0, 4, result), "bad width, extent or offset");
    auto invalid = field;
    invalid.signature.result = {Kind::FieldHandle};
    check(!linked_byte_read(invalid, count, 0, 1, result), "UInt32 table treated as bytes");
    invalid = field;
    invalid.data.at(1) = 256;
    check(!linked_byte_read(invalid, count, 0, 2, result), "accepted non-byte value");
    check(result == 0xdeadbeefu, "rejection changed output");
}

void check_packed_reads() {
    LinkedEdge field;
    field.kind = LinkedKind::FieldToken;
    field.field = LinkedField::PackedBytes;
    field.signature.result = linked_byte_handle;
    field.data = {0x80302010u, 0xffc0b0a0u};
    uint32_t result = 0;
    check(linked_table_count(field) == 8 &&
          linked_byte_read(field, 8, 0, 1, result) && result == 0x10u &&
          linked_byte_read(field, 8, 3, 2, result) && result == 0xa080u &&
          linked_byte_read(field, 8, 7, 1, result) && result == 0xffu, "packed byte order");
    check(!linked_byte_read(field, 8, 7, 2, result) && !linked_byte_read(field, 2, 0, 1, result) &&
          !linked_byte_offset(field, 8, 1, UINT64_MAX, result), "packed byte bounds");
    field.signature.result = {Kind::FieldHandle};
    check(!linked_table_count(field) && !linked_byte_read(field, 8, 0, 1, result) &&
          result == 0xffu, "packed byte identity and rejection output");
}

void check_numeric_reads(const LinkedEdge& field, const Bytes& input) {
    const auto count = static_cast<uint32_t>(input.size());
    check(count >= 8, "missing numeric table");
    for (uint32_t start = 0; start <= count - 8; ++start) {
        uint64_t actual = 0;
        check(linked_byte_read_r8(field, count, start, actual), "unaligned Double");
        for (uint32_t i = 0; i < 8; ++i)
            check(static_cast<uint8_t>(actual >> (8 * i)) == input[start + i], "Double bit pattern");
    }
    uint64_t result = UINT64_MAX;
    check(!linked_byte_read_r8(field, count, count - 7, result) &&
          !linked_byte_read_r8(field, count, UINT32_MAX, result) &&
          !linked_byte_read_r8(field, count - 1, 0, result) &&
          !linked_byte_read_r8(field, count + 1, 0, result), "accepted invalid Double extent");
    auto invalid = field;
    invalid.signature.result = {Kind::FieldHandle};
    check(!linked_byte_read_r8(invalid, count, 0, result), "Double from non-byte table");
    invalid = field;
    invalid.data[4] = 256;
    check(!linked_byte_read_r8(invalid, count, 0, result) && result == UINT64_MAX,
          "invalid middle byte or changed rejected result");
}

void check_numeric_service(const Module& module) {
    for (const auto& method : module.image.methods) {
        if (method.type != "System.Globalization.CharUnicodeInfo" || method.name != "GetNumericValueNoBoundsCheck")
            continue;
        LinkedFunction body;
        auto& fn = body.function;
        body.module = &module;
        body.scope.image = fn.origin = &module.image;
        body.scope.entry = method.token;
        fn.method = &method;
        fn.owner = module.owners.at(method.token);
        check(linked_span_signature(module, method, body.slots) && linked_span_locals(module, method, fn.locals),
              "numeric reader signature");
        fn.signature = body.slots.signature;
        decode(module, fn);
        for (const auto& ins : fn.code) {
            if (ins.op != 0x28 || ins.operand >> 24 != 43) continue;
            const auto coded = module.tables.get(43, ins.operand & 0xffffffu, 0);
            if (coded & 1u) continue;
            const auto& target = module.image.methods.at((coded >> 1) - 1);
            if (target.name != "ReadUnaligned") continue;
            LinkedEdge edge;
            check(linked_span_service(body, target, {0x0a, 1, 0x0d}, edge) &&
                  edge.kind == LinkedKind::ReadUnalignedR8 && valid_linked_internal_call(body, ins, edge),
                  "missing Double read service");
            check(!linked_span_service(body, target, {0x0a, 1, 0x0a}, edge) &&
                  !linked_span_service(body, target, {0x0a, 1, 0x0b}, edge) &&
                  !linked_span_service(body, target, {0x0a, 1, 7}, edge), "wrong generic read type");
            edge.signature.result = {Kind::I64};
            check(!valid_linked_internal_call(body, ins, edge), "substituted Double result");
            return;
        }
    }
    throw std::runtime_error("missing numeric reader");
}

void verify_getter(const Module& module, const Method& getter, const LinkedByteTable& table) {
    LinkedFunction body;
    auto& fn = body.function;
    body.module = &module;
    body.scope.image = fn.origin = &module.image;
    body.scope.entry = getter.token;
    fn.method = &getter;
    fn.owner = module.owners.at(getter.token);
    check(linked_span_signature(module, getter, body.slots), "missing byte signature");
    fn.signature = body.slots.signature;
    decode(module, fn);
    check(fn.code.size() == 4, "getter length");
    auto& field = body.edges[fn.code.front().il];
    auto& ctor = body.edges[fn.code.at(2).il];
    check(linked_byte_table_edge(body, fn.code.front(), field) &&
          linked_byte_table_edge(body, fn.code.at(2), ctor), "missing byte edge");
    check(field.data == std::vector<uint32_t>(table.bytes.begin(), table.bytes.end()) &&
          field.signature.result == linked_byte_handle && ctor.signature.result == linked_byte_span,
          "wrong table representation");
    verify_linked(body);
    check_reads(field, table.bytes);
    if (getter.name == "get_NumericValues") {
        check_numeric_reads(field, table.bytes);
        check_numeric_service(module);
        std::cout << "PASS checked Double reads=" << std::dec << table.bytes.size() - 7
                  << " and generic read type guards\n";
    }
    auto reject = [&]() {
        try {
            verify_linked(body);
        } catch (const novaclr::ir::Error& e) {
            if (e.status == 3 || e.status == 5) return;
            throw;
        }
        throw std::runtime_error("accepted altered byte table frame");
    };
    field.data.front() ^= 1u;
    reject();
    field.data.front() ^= 1u;
    field.signature.result = {Kind::FieldHandle};
    reject();
    field.signature.result = linked_byte_handle;
    ctor.signature.result = {Kind::LinkedU32Span};
    reject();
    ctor.signature.result = linked_byte_span;
    fn.code.at(1).operand ^= 1u;
    reject();
    fn.code.at(1).operand ^= 1u;
    verify_linked(body);
}

void mutations(Image& image, const Module& module, const Method& getter, const LinkedByteTable& valid) {
    const auto& ctor = image.methods.at((valid.constructor & 0xffffffu) - 1);
    unsigned rejected = 0;
    auto corrupt = [&](size_t pos, uint8_t mask) {
        image.bytes.at(pos) ^= mask;
        LinkedByteTable out{{19, 27}, 1, 2, 3, 4};
        bool refused = false;
        try {
            refused = !linked_byte_table(module, getter, out);
        } catch (const novaclr::ir::Error& e) {
            refused = e.status == 3 || e.status == 5;
        } catch (const md::ParseError& e) {
            refused = e.status == 3 || e.status == 5;
        }
        image.bytes.at(pos) ^= mask;
        check(refused, "accepted altered IL");
        check(out.bytes == Bytes{19, 27} && out.field == 1 && out.constructor == 2 &&
              out.reference_test == 3 && out.instructions == 4, "changed rejected output");
        LinkedByteTable restored;
        check(linked_byte_table(module, getter, restored) && restored.bytes == valid.bytes,
              "failed recovery after mutation");
        ++rejected;
    };
    const auto start = getter.il_offset;
    const auto init = ctor.il_offset;
    check(getter.il_size == 16 && ctor.il_size == 46, "fixture shape changed");
    corrupt(start, 1);                  // ldsflda replaced with ldsfld
    corrupt(start + 6, 1);              // wrong length
    corrupt(start + 11, 1);             // different constructor MemberRef
    corrupt(start + 15, 1);             // missing return
    corrupt(init + 1, 1);               // different MethodSpec
    corrupt(init + 5, 1);               // inverted guard
    corrupt(init + 6, 1);               // invalid branch
    corrupt(init + 23, 1);              // changed length guard constant
    corrupt(init + 24, 1);              // wrong comparison
    corrupt(init + 32, 7);              // wrong source argument
    corrupt(init + 34, 3);              // wrong destination field
    corrupt(init + 39, 7);              // wrong length source
    corrupt(init + 41, 3);              // wrong length field
    std::cout << "PASS " << rejected << " rejections and recoveries\n";
}

LinkedByteTable verify(int argc, char** argv) {
    auto bytes = read_file(argv[1]);
    auto image = md::parse_image(bytes.data(), bytes.size());
    Module module(image);
    LinkedByteTable first;
    size_t total = 0;
    for (int i = 2; i < argc; i += 3) {
        const auto method = token(argv[i]);
        check(method >> 24 == 6, "invalid MethodDef");
        const auto& getter = image.methods.at((method & 0xffffffu) - 1);
        LinkedByteTable table;
        std::cout << std::hex << method << ' ' << getter.name << std::endl;
        check(linked_byte_table(module, getter, table), "initializer rejected");
        check(table.field == token(argv[i + 1]) && table.constructor == 0x06001cd6u &&
              table.reference_test == 0x06008134u, "unverified storage or constructor");
        check(table.bytes == read_file(argv[i + 2]), "byte mismatch");
        std::cout << "ctor=" << std::hex << table.constructor << " field=" << table.field
                  << std::dec << " bytes=" << table.bytes.size() << " steps=" << table.instructions << '\n';
        verify_getter(module, getter, table);
        total += table.bytes.size();
        if (i == 2) {
            mutations(image, module, getter, table);
            first = std::move(table);
        }
    }
    std::cout << "PASS " << (argc - 2) / 3 << " frames, 4 mutations each\n";
    std::cout << "PASS " << (argc - 2) / 3 << " tables, " << total << " bytes\n";
    std::cout << "PASS byte reads=" << total << " UInt16 reads=" << total - (argc - 2) / 3 << '\n';
    return first;
}
}  // namespace

int main(int argc, char** argv) try {
    check(argc >= 5 && (argc - 2) % 3 == 0, "expected core and method/field/file triples");
    check_packed_reads();
    const auto result = verify(argc, argv);
    check(result.bytes == read_file(argv[4]), "borrowed pointer after input release");
    return 0;
} catch (const md::ParseError& e) {
    std::cerr << "metadata " << e.status << " @" << e.offset << " " << e.reason << std::endl;
    return 1;
} catch (const novaclr::ir::Error& e) {
    std::cerr << "unexpected IL error " << e.status << std::endl;
    return 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << std::endl;
    return 1;
}
