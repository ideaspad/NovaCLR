// TASK-025/026. Check the projection of ECMA-335 II.23.2 MethodDefSig
// and MethodRefSig after a caller has bound the method's type arguments.
#include "metadata/image.h"
#include "novaclr.h"
#include "vm/typed/linked_signature.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace novaclr::vm::typed;
using Bytes = std::vector<uint8_t>;
using Types = std::vector<Type>;

void check(bool condition, const char* label) {
    if (!condition) throw std::runtime_error(label);
}

bool same(const LinkedSignature& a, const LinkedSignature& b) {
    return a.result == b.result && a.parameters == b.parameters &&
           a.readonly_parameters == b.readonly_parameters && a.out_parameters == b.out_parameters &&
           a.signature.instance == b.signature.instance &&
           a.signature.result == b.signature.result && a.signature.parameters == b.signature.parameters;
}

void verify_i4_references() {
    const Bytes mixed{0, 4, 8, 8, 0x10, 8, 0x10, 8, 0x10, 8};
    LinkedSignature slots;
    slots.readonly_parameters = slots.out_parameters = 0xffffffffu;
    check(linked_integer_reference(mixed, slots) && slots.result == 8 &&
          slots.signature.result == Type{Kind::I32} && !slots.signature.instance &&
          slots.parameters == Bytes{8, 0x10, 0x10, 0x10} &&
          slots.signature.parameters == Types{{Kind::I32}, {Kind::ByRef}, {Kind::ByRef}, {Kind::ByRef}} &&
          !slots.readonly_parameters && !slots.out_parameters, "MemberRef inferred directions");
    check(linked_integer_reference({0, 2, 8, 0x10, 9, 0x10, 8}, slots) &&
          slots.signature.parameters == Types{{Kind::ByRef, 9}, {Kind::ByRef}},
          "BYREF U4 lost unsigned element");
    check(linked_integer_reference({0, 3, 10, 0x10, 10, 0x10, 11, 0x10, 9}, slots) &&
          slots.signature.parameters == Types{{Kind::NativeAddress, 10}, {Kind::NativeAddress, 11},
                                               {Kind::ByRef, 9}} &&
          slots.result == 10 && slots.signature.result == Type{Kind::I64}, "mixed integer borrow identity");
    const auto before = slots;
    for (const auto& rejected : std::vector<Bytes>{
             {}, {0, 0, 1}, {0, 1, 8, 8}, {0, 1, 8, 0x10}, {0, 1, 8, 0x10, 8, 0},
             {0, 1, 8, 0x10, 7}, {0, 1, 8, 0x10, 2}, {0, 1, 8, 0x10, 0x10, 8},
             {0, 1, 8, 0x10, 0x18}, {0, 1, 8, 0x10, 0x19}, {0, 1, 0x10, 10, 0x10, 10},
             {0, 1, 0x10, 8, 0x10, 8}, {0, 1, 0x0e, 0x10, 8}, {0, 2, 8, 0x10, 8, 0x1c},
             {0, 1, 8, 0x1f, 5, 0x10, 8}, {0, 1, 8, 0x10, 0x20, 5, 8},
             {0x20, 1, 8, 0x10, 8}, {0x10, 1, 1, 8, 0x10, 8}, {5, 1, 8, 0x10, 8}}) {
        check(!linked_integer_reference(rejected, slots) && same(before, slots), "invalid BYREF I4 signature");
    }
    Bytes limit{0, 32, 1};
    for (int i = 0; i < 32; ++i) limit.insert(limit.end(), {0x10, 8});
    check(linked_integer_reference(limit, slots) && slots.signature.result == Type{Kind::Void} &&
          slots.signature.parameters == Types(32, Type{Kind::ByRef}), "maximum BYREF I4 parameters");
    const auto full = slots;
    limit[1] = 33;
    limit.push_back(8);
    check(!linked_integer_reference(limit, slots) && same(full, slots), "excess BYREF I4 parameters");
    check(!linked_signature(mixed, 0, true, slots) && !linked_signature(mixed, 0, false, slots) &&
          same(full, slots), "ordinary scalar signature acquired a byref");
}

void verify_statics() {
    LinkedSignature slots;
    // Static void M(bool, char, sbyte, byte, short, ushort, int, uint, long,
    //               ulong, float, double, nint, nuint). The small widths share
    //               an evaluation stack kind but retain their storage tags.
    const Bytes tags{2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 0x18, 0x19};
    Bytes blob{0, 14, 1};
    blob.insert(blob.end(), tags.begin(), tags.end());
    const auto native = sizeof(void*) == 4 ? Kind::I32 : Kind::I64;
    const Types stack{{Kind::I32, 2}, {Kind::I32}, {Kind::I32}, {Kind::I32}, {Kind::I32},
                      {Kind::I32}, {Kind::I32}, {Kind::I32}, {Kind::I64}, {Kind::I64},
                      {Kind::F32}, {Kind::F64}, {native}, {native}};
    check(linked_signature(blob, 0, false, slots), "external static void");
    check(!slots.signature.instance && slots.result == 1 && slots.signature.result == Type{Kind::Void} &&
          slots.parameters == tags && slots.signature.parameters == stack, "mixed-width void slots");
    auto borrowed = blob;
    ++borrowed[1];
    borrowed.insert(borrowed.end(), {0x10, 8});
    auto mixed_types = stack;
    mixed_types.push_back({Kind::ByRef});
    auto mixed_tags = tags;
    mixed_tags.push_back(0x10);
    LinkedSignature mixed;
    check(linked_integer_reference(borrowed, mixed) && mixed.parameters == mixed_tags &&
          mixed.signature.parameters == mixed_types, "BYREF I4 changed a neighboring scalar");

    const auto before = slots;
    for (const auto& rejected : std::vector<Bytes>{
             {}, {0, 0}, {0, 1, 8, 1}, {0, 1, 8}, {0, 0, 1, 8}, {0, 0x80, 0, 8},
             {0x20, 0, 1}, {5, 1, 8, 8}, {5, 1, 8, 0x41, 8}, {0, 1, 1, 0x0e},
             {0, 0, 0x1c}, {0, 1, 8, 0x10, 8}, {0, 1, 8, 0x0f, 8}, {0, 1, 8, 0x1d, 8},
             {0, 1, 8, 0x1b, 0, 0, 1}, {0, 1, 8, 0x1f, 5, 8}, {0, 0, 0x20, 5, 8},
             {0, 0, 0x11, 5}, {0, 1, 1, 0x13, 0}, {0, 0, 0x1e, 0}}) {
        check(!linked_signature(rejected, 0, false, slots) && same(before, slots),
              "unsupported or malformed external slot changed the projection");
    }
    check(linked_signature({0, 2, 1, 0x0e, 0x1c}, 0, true, slots) &&
          slots.signature.parameters == Types{{Kind::String}, {Kind::Object}},
          "internal reference slots");
    check(linked_signature({0, 0, 1}, 0, false, slots) &&
          slots.parameters.empty() && slots.signature.parameters.empty(), "parameterless void recovery");
}

void verify_method_arguments() {
    // Static !!1 Pick<T, U, V>(!!2, !!0, !!1, !!0). Repeated and permuted
    // variables exercise the actual indexes, including the return value.
    const Bytes pick{0x10, 3, 4, 0x1e, 1, 0x1e, 2, 0x1e, 0, 0x1e, 1, 0x1e, 0};
    LinkedSignature slots;
    check(linked_signature(pick, Bytes{4, 13, 11}, false, slots) &&
          slots.result == 13 && slots.signature.result == Type{Kind::F64} &&
          slots.parameters == Bytes{11, 4, 13, 4} &&
          slots.signature.parameters == Types{{Kind::I64}, {Kind::I32}, {Kind::F64}, {Kind::I32}},
          "mixed method substitution");
    check(linked_signature(pick, Bytes{7, 9, 8}, false, slots) &&
          slots.result == 9 && slots.parameters == Bytes{8, 7, 9, 7} &&
          slots.signature.parameters == Types(4, Type{Kind::I32}), "equal stack kinds retain widths");

    const auto before = slots;
    for (const auto& arguments : std::vector<Bytes>{
             {}, {8}, {8, 9}, {8, 9, 10, 11}, {8, 0, 9}, {8, 1, 9}, {8, 0x0e, 9},
             {8, 0x10, 9}, {8, 0x11, 9}, {8, 0x1c, 9}, {8, 0x1e, 9}}) {
        check(!linked_signature(pick, arguments, true, slots) && same(before, slots),
              "invalid argument changed the projection");
    }
    for (const auto& rejected : std::vector<Bytes>{
             {0, 0, 1}, {0x10, 2, 0, 0x1e, 2}, {0x10, 2, 1, 1, 0x1e, 2},
             {0x10, 2, 1, 1, 0x1e, 0x80, 1}, {0x10, 2, 1, 1, 0x13, 0},
             {0x10, 2, 0, 0x1e}, {0x30, 2, 0, 1}, {0x10, 2, 0, 1, 8}}) {
        check(!linked_signature(rejected, Bytes{8, 9}, false, slots) && same(before, slots),
              "open or malformed generic method");
    }
    check(!linked_signature({0x10, 2, 0, 1}, Bytes{8, 0x1c}, false, slots) && same(before, slots),
          "non-scalar generic argument cannot be ignored even when unused");
    check(!linked_signature({0x10, 9, 0, 1}, Bytes(9, 8), false, slots) && same(before, slots),
          "method argument limit");

    Bytes boundary{0x10, 8, 32, 0x1e, 7};
    for (uint8_t i = 0; i != 32; ++i) {
        boundary.push_back(0x1e);
        boundary.push_back(i % 8);
    }
    const Bytes arguments{2, 3, 4, 8, 11, 12, 13, 0x19};
    check(linked_signature(boundary, arguments, false, slots) &&
          slots.result == 0x19 && slots.parameters.size() == 32, "signature limits");
    for (size_t i = 0; i < slots.parameters.size(); ++i) {
        check(slots.parameters[i] == arguments[i % 8], "boundary method argument index");
    }
    const auto full = slots;
    boundary[2] = 33;
    boundary.push_back(8);
    check(!linked_signature(boundary, arguments, false, slots) && same(full, slots), "parameter limit");
    const Bytes single{0x10, 1, 1, 1, 0x1e, 0};
    LinkedSignature helper;
    check(linked_signature(single, 8, false, helper) && linked_signature(single, Bytes{8}, false, slots) &&
          same(helper, slots), "single-argument compatibility");
}

void verify_two_scopes() {
    // static !1 Select<!!0, !!1>(!!0, !0, !!1, !1) on Projection<!0, !1>.
    const Bytes select{0x10, 2, 4, 0x13, 1, 0x1e, 0, 0x13, 0, 0x1e, 1, 0x13, 1};
    LinkedSignature slots;
    check(linked_signature(select, {4, 6}, {7, 5}, false, slots) &&
          slots.result == 6 && slots.parameters == Bytes{7, 4, 5, 6} &&
          slots.signature.parameters == Types(4, Type{Kind::I32}), "two narrow generic scopes");
    check(linked_signature(select, {8, 10}, {12, 13}, false, slots) &&
          slots.signature.result == Type{Kind::I64} && slots.result == 10 &&
          slots.parameters == Bytes{12, 8, 13, 10} &&
          slots.signature.parameters == Types{{Kind::F32}, {Kind::I32}, {Kind::F64}, {Kind::I64}},
          "two wide generic scopes");
    const auto before = slots;
    for (const auto& rejected : std::vector<Bytes>{{}, {8}, {4, 0x1c}, {0x1e, 8}, Bytes(9, 8)}) {
        check(!linked_signature(select, rejected, {8, 9}, false, slots) && same(before, slots),
              "invalid declaring arguments changed the result");
        check(!linked_signature(select, {8, 9}, rejected, false, slots) && same(before, slots),
              "invalid method arguments changed the result");
    }
    check(linked_signature({0, 1, 0x13, 0, 0x13, 1}, {10, 13}, {}, false, slots) &&
          slots.result == 10 && slots.parameters == Bytes{13},
          "nongeneric method declared by a closed type");
}

// Storage metadata is part of the ABI-independent frame, not just its
// evaluation type. Derive the latter independently of the projection code.
Type expected_type(uint8_t tag, bool local, bool parameter = false) {
    switch (tag) {
    case 2: case 3: case 4: case 5: case 6: case 7: case 9:
        return {Kind::I32, (local || (parameter && tag == 2)) ? tag : 0u};
    case 8: return {Kind::I32};
    case 10: case 11: return {Kind::I64};
    case 12: return {Kind::F32};
    case 13: return {Kind::F64};
    case 0x18: case 0x19: return {sizeof(void*) == 4 ? Kind::I32 : Kind::I64};
    default: throw std::runtime_error("invalid reference slot tag");
    }
}

void verify_i4_definitions(const Module& module) {
    const auto& image = module.image;
    const auto& tables = module.tables;
    const auto find = [&](const char* name, const char* owner = "Directions") -> const Method& {
        for (const auto& method : image.methods) {
            if (method.type == owner && method.name == name) return method;
        }
        throw std::runtime_error("missing BYREF I4 definition");
    };
    LinkedSignature slots;
    const auto accepts = [&](const Method& method, uint32_t readonly_mask, uint32_t out_mask) {
        check(linked_integer_definition(module, method, slots) && slots.readonly_parameters == readonly_mask &&
              slots.out_parameters == out_mask, "incorrect BYREF I4 directions");
        const auto* data = image.bytes.data() + method.signature_offset;
        LinkedSignature shape;
        check(linked_integer_reference(Bytes(data, data + method.signature_size), shape) &&
              !shape.readonly_parameters && !shape.out_parameters, "direction leaked into reference");
        shape.readonly_parameters = readonly_mask;
        shape.out_parameters = out_mask;
        check(same(shape, slots), "reference and definition shape mismatch");
    };
    accepts(find("Write"), 0, 1);
    accepts(find("Read"), 1, 0);
    accepts(find("Location"), 1, 0);
    accepts(find("Unsigned"), 0, 0);
    check(slots.signature.parameters == Types{{Kind::ByRef, 9}}, "unsigned definition became signed");
    const auto& with_return = find("WithReturn");
    accepts(with_return, 1, 2);
    accepts(find("Add"), 0, 0);
    accepts(find("Last"), 0x80000000u, 1);
    const auto& mixed = find("Mixed");
    accepts(mixed, 8, 4);
    const auto before = slots;
    const auto copy = mixed;
    check(!linked_integer_definition(module, copy, slots) && same(before, slots), "unowned BYREF I4 MethodDef");
    for (auto name : {"RawIn", "Both", "Optional", "Escape", "Generic"}) {
        check(!linked_integer_definition(module, find(name), slots) && same(before, slots), name);
    }
    check(!linked_integer_definition(module, find("Add", "GenericOwner`1"), slots) && same(before, slots),
          "generic declaring type accepted");

    // Reload each edited image so that the verifier sees its own MethodDef
    // and tables. Each change leaves a structurally readable DLL.
    const auto row = mixed.token & 0xffffffu;
    const auto param = tables.get(6, row, 5);
    const auto reject = [&](size_t at, uint32_t from, uint32_t to, const char* label,
                            uint32_t target = 0) {
        auto bytes = image.bytes;
        do {
            check(bytes.at(at) == static_cast<uint8_t>(from), "BYREF I4 mutation drift");
            bytes[at++] = static_cast<uint8_t>(to);
            from >>= 8;
            to >>= 8;
        } while (from || to);
        const auto bad = novaclr::metadata::parse_image(bytes.data(), bytes.size());
        const Module altered(bad);
        check(!linked_integer_definition(altered, bad.methods.at((target ? target : row) - 1), slots) &&
              same(before, slots), label);
    };
    reject(tables.offset(8, param, 0), 0, 2, "out scalar");
    reject(tables.offset(8, param + 1, 1), 2, 1, "duplicate parameter");
    reject(tables.offset(8, param + 2, 1), 3, 0, "return parameter");
    reject(tables.offset(8, param + 3, 0), 1, 0, "in changed to ref");
    reject(tables.offset(8, param + 3, 0), 1, 2, "in changed to out");
    uint32_t attr = 1;
    while (attr <= tables.count(12) && tables.get(12, attr, 0) != ((param + 3) << 5 | 4u)) ++attr;
    check(attr <= tables.count(12), "missing C# readonly marker");
    const auto ctor = tables.get(12, attr, 1) >> 3;
    const auto type = tables.get(10, ctor, 0) >> 3;
    const auto assembly = tables.get(1, type, 0) >> 2;
    reject(tables.blob(tables.get(12, attr, 2)).offset, 1, 0, "invalid readonly payload");
    // The compiler shares the constructor blob with unrelated MethodDefs.
    // Point this MemberRef alone at a static void signature.
    const auto main_row = find("Main", "Oracle").token & 0xffffffu;
    reject(tables.offset(10, ctor, 2), tables.get(10, ctor, 2), tables.get(6, main_row, 4),
           "invalid readonly constructor");
    reject(tables.offset(35, assembly, 0), 10, 9, "foreign readonly assembly");
    const auto with_row = with_return.token & 0xffffffu;
    const auto result = tables.get(6, with_row, 5);
    check(tables.get(8, result, 1) == 0 && tables.get(8, result + 1, 1) == 1 &&
          tables.get(8, result + 2, 1) == 2, "expected result metadata before readonly and out");
    reject(tables.offset(8, result, 1), 0, 1, "nonzero return sequence", with_row);
    reject(tables.offset(8, result, 0), 0, 2, "return direction flags", with_row);
    reject(tables.offset(8, result + 1, 1), 1, 0, "second return sequence", with_row);
    reject(tables.offset(8, result + 1, 0), 1, 0, "ref readonly changed to ref", with_row);
    reject(tables.offset(8, result + 1, 0), 1, 2, "ref readonly changed to out", with_row);
    uint32_t marker = 1;
    while (marker <= tables.count(12) && tables.get(12, marker, 0) != ((result + 1) << 5 | 4u)) ++marker;
    check(marker <= tables.count(12), "missing C# ref readonly marker");
    const auto location = tables.get(12, marker, 1) >> 3;
    reject(tables.offset(10, location, 2), tables.get(10, location, 2), tables.get(6, main_row, 4),
           "invalid location constructor", with_row);
    reject(tables.blob(tables.get(12, marker, 2)).offset, 1, 0, "invalid location payload", with_row);
    reject(tables.offset(35, assembly, 0), 10, 9, "foreign location assembly", with_row);
    accepts(with_return, 1, 2);
    accepts(mixed, 8, 4);
    std::puts("Linked BYREF I4 directions checked");
}

void verify_fixture(const char* path, const char* expected) {
    std::ifstream input(path, std::ios::binary);
    std::ifstream rows(expected);
    check(input && rows, "fixture or reflection output unavailable");
    const Bytes bytes{std::istreambuf_iterator<char>{input}, std::istreambuf_iterator<char>{}};
    const auto image = novaclr::metadata::parse_image(bytes.data(), bytes.size());
    const Module module(image);
    std::string line;
    std::set<Bytes> seen;
    std::set<uint8_t> covered;
    size_t total = 0;
    while (std::getline(rows, line)) {
        std::istringstream data(line);
        const auto read = [&]() {
            uint32_t value = 0;
            check(static_cast<bool>(data >> value), "truncated reference row");
            return value;
        };
        const auto tag = [&]() {
            const auto value = read();
            check(value <= UINT8_MAX, "invalid reference slot");
            return static_cast<uint8_t>(value);
        };
        const auto method = [&](const char* name) -> const Method& {
            const auto token = read();
            const auto& result = image.methods.at((token & 0xffffffu) - 1);
            check(result.token == token && result.name == name, "wrong reflected method");
            return result;
        };
        const auto& select = method("Select");
        const auto& empty = method("Empty");
        const auto& unsupported = method("WithReference");
        const Bytes declaring{tag(), tag()};
        const Bytes arguments{tag(), tag()};
        check(seen.insert({declaring[0], declaring[1], arguments[0], arguments[1]}).second,
              "duplicate reflected closure");
        const auto result = tag();
        const Bytes parameters{tag(), tag(), tag(), tag()};
        const auto count = read();
        check(count >= 4 && count == select.local_count, "reflected local count");
        Types local_types;
        for (uint32_t i = 0; i < count; ++i) {
            const auto code = tag();
            local_types.push_back(expected_type(code, true));
            covered.insert(code);
        }
        data >> std::ws;
        check(data.eof(), "trailing reference row data");
        const auto* payload = image.bytes.data() + select.signature_offset;
        LinkedSignature projection;
        check(linked_signature(Bytes(payload, payload + select.signature_size), declaring,
                               arguments, false, projection), "reflected signature projection");
        check(projection.result == result && projection.signature.result == expected_type(result, false) &&
              projection.parameters == parameters && projection.signature.parameters.size() == parameters.size(),
              "closed result or storage tags differ from reflection");
        for (size_t i = 0; i < parameters.size(); ++i) {
            check(projection.signature.parameters[i] == expected_type(parameters[i], false, true),
                  "reflected parameter type");
        }
        Types locals;
        check(linked_locals(module, select, declaring, arguments, locals) &&
              locals == local_types, "closed local types differ from reflection");
        total += locals.size();
        const auto copy = select;
        check(!linked_locals(module, copy, declaring, arguments, locals) && locals == local_types,
              "non-owned MethodDef accepted");
        check(!linked_locals(module, unsupported, declaring, arguments, locals) && locals == local_types,
              "reference local accepted");
        // Empty has no variable to expose an arity error. Validate both
        // scopes against GenericParam even when no slot references them.
        for (const auto& wrong : std::vector<Bytes>{{}, {8}, {8, 8, 8}, {8, 0x1c}}) {
            check(!linked_locals(module, empty, wrong, arguments, locals) && locals == local_types,
                  "unused declaring arguments not checked");
            check(!linked_locals(module, empty, declaring, wrong, locals) && locals == local_types,
                  "unused method arguments not checked");
        }
        check(linked_locals(module, empty, declaring, arguments, locals) && locals.empty(),
              "empty local signature recovery");
        check(linked_locals(module, select, declaring, arguments, locals) && locals == local_types,
              "failed projection polluted the next call");
    }
    check(rows.eof() && seen.size() == 4 && covered.size() == 14, "incomplete reflection coverage");
    std::printf("Linked locals checked %zu closures, %zu slots\n", seen.size(), total);
    verify_i4_definitions(module);
}

void require_status(int32_t status) {
    if (status == 0) return;
    char message[1024]{};
    uint32_t needed = 0;
    novaclr_diagnostic(message, sizeof(message), &needed);
    throw std::runtime_error("ABI status " + std::to_string(status) + " " + message);
}

void verify_execution(const char* caller, const char* dependency, const char* expected) {
    constexpr uint32_t count = 16;
    std::array<int32_t, count> inputs{}, outputs{}, actual{};
    std::ifstream rows(expected);
    for (uint32_t i = 0; i < count; ++i) {
        check(static_cast<bool>(rows >> inputs[i] >> outputs[i]), "missing call reference");
    }
    rows >> std::ws;
    check(rows.eof(), "trailing call reference");
    struct Context {
        uint64_t handle = 0;
        ~Context() { if (handle) novaclr_destroy(handle); }
    } context;
    require_status(novaclr_create(NOVACLR_ABI_V1, &context.handle));
    const auto load = [&](const char* path) {
        std::ifstream input(path, std::ios::binary);
        const Bytes bytes{std::istreambuf_iterator<char>{input}, std::istreambuf_iterator<char>{}};
        check(!bytes.empty() && bytes.size() <= UINT32_MAX && !input.bad(), "missing call image");
        uint64_t assembly = 0;
        require_status(novaclr_load(context.handle, bytes.data(), static_cast<uint32_t>(bytes.size()), &assembly));
        return assembly;
    };
    const auto image = load(caller);
    uint64_t method = 0;
    require_status(novaclr_resolve(context.handle, image, "NarrowCalls", "Run", "i32(i32)", &method));
    constexpr int32_t sentinel = 0x55aa33cc;
    actual.fill(sentinel);
    check(novaclr_invoke_i32_batch(context.handle, method, inputs.data(), 1, count, actual.data()) == 5,
          "missing linked dependency was not rejected");
    for (const auto value : actual) check(value == sentinel, "partial batch publication");
    load(dependency);
    for (uint32_t i = 0; i < count; ++i) {
        int32_t value = sentinel;
        require_status(novaclr_invoke_i32(context.handle, method, &inputs[i], 1, &value));
        check(value == outputs[i], "linked local result mismatch");
    }
    require_status(novaclr_invoke_i32_batch(context.handle, method, inputs.data(), 1, count, actual.data()));
    check(actual == outputs, "linked local batch mismatch");
    require_status(novaclr_destroy(context.handle));
    context.handle = 0;
    std::printf("Linked local calls checked %u singles and %u batch rows\n", count, count);
}

void verify_nominal_shape() {
    // The caller must separately prove that each operand resolves to Decimal.
    // TypeDef 1, TypeRef 32, TypeDef 4096 exercise all compressed widths.
    const Bytes members{0, 2, 0x11, 4, 0x11, 0x80, 0x81, 0x11, 0xc0, 0, 0x40, 0};
    DecimalShape shape;
    check(decimal_shape(members, false, shape) &&
          shape.tokens == std::vector<uint32_t>{0x02000001, 0x01000020, 0x02001000} &&
          shape.slots.signature.result == Type{Kind::Decimal} &&
          shape.slots.signature.parameters == Types(2, Type{Kind::Decimal}), "nominal token order");

    const auto before = shape;
    for (const auto& rejected : std::vector<Bytes>{
             {0, 0, 0x11, 0}, {0, 0, 0x11, 6}, {0, 0, 0x11, 0x80, 4}, {0, 0, 0x11, 0xc0},
             {0, 0, 0x11, 0xc4, 0, 0, 0}, {0, 0, 0x11, 4, 4}, {0, 1, 1, 0x11, 4},
             {0, 0, 0x10, 0x11, 4}, {0, 1, 8, 0x10, 0x11, 4}, {0, 0, 0x1f, 5, 0x11, 4}}) {
        check(!decimal_shape(rejected, false, shape) && before.tokens == shape.tokens &&
              same(before.slots, shape.slots), "invalid nominal shape changed the projection");
    }
    const Bytes ctor{0x20, 2, 1, 0x10, 0x11, 4, 8};
    check(!decimal_shape(ctor, false, shape) &&
          !decimal_shape({0x20, 2, 1, 0x10, 0x11, 4, 9}, true, shape) &&
          !decimal_shape({0x20, 2, 1, 0x11, 4, 8}, true, shape) &&
          before.tokens == shape.tokens && same(before.slots, shape.slots), "constructor boundaries");
    check(decimal_shape(ctor, true, shape) && shape.slots.signature.instance &&
          shape.slots.signature.result == Type{Kind::Void} &&
          shape.slots.signature.parameters == Types{{Kind::DecimalAddress}, {Kind::I32}} &&
          shape.tokens == std::vector<uint32_t>{0x02000001}, "verified constructor shape");
}
}  // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 3 || argc == 5) {
            verify_fixture(argv[1], argv[2]);
            if (argc == 5) verify_execution(argv[1], argv[3], argv[4]);
            return 0;
        }
        check(argc == 1, "usage: linked_signature_test [LinkedLocals.dll slots.txt [Narrow.dll calls.txt]]");
        verify_statics();
        verify_i4_references();
        verify_method_arguments();
        verify_two_scopes();
        verify_nominal_shape();
        std::puts("Linked static and generic signature projection OK");
        return 0;
    } catch (const novaclr::metadata::ParseError& error) {
        std::fprintf(stderr, "metadata at %zu: %s\n", error.offset, error.reason);
        return 1;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
