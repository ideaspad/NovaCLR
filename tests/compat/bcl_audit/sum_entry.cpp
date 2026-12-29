#include "metadata/assembly_refs.h"
#include "vm/loading/load_context.h"
#include "vm/typed/local_method_spec.h"

#include <array>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace novaclr::metadata;
namespace typed = novaclr::vm::typed;
using Bytes = std::vector<uint8_t>;

void check(bool valid, const char* reason) {
    if (!valid) throw std::runtime_error(reason);
}

Bytes read(const char* path) {
    std::ifstream input(path, std::ios::binary);
    check(input.good(), "missing image");
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

// Leave unrelated framework dependencies outside this declaration-only test.
std::vector<std::string> leaves(const std::vector<Bytes>& images) {
    std::set<std::string> refs;
    for (const auto& bytes : images) {
        const PeView pe(bytes);
        const Tables tables(pe);
        for (uint32_t rid = 1; rid <= tables.count(35); ++rid)
            refs.insert(read_assembly_ref(pe, tables, rid));
    }
    for (const auto& bytes : images) {
        const PeView pe(bytes);
        refs.erase(token_identity(pe, Tables(pe)));
    }
    return {refs.begin(), refs.end()};
}

template<class F>
void rejects(int status, F action) {
    try {
        action();
    } catch (const ParseError& e) {
        if (e.status != status) throw;
        return;
    }
    throw std::runtime_error("unexpected declaration");
}

typed::Function decoded(const typed::Module& module, const Method& method) {
    typed::Function body;
    body.method = &method;
    typed::decode(module, body);
    check(!body.code.empty(), "empty Sum dependency");
    return body;
}

uint32_t call_at(const typed::Function& body, uint32_t offset) {
    for (const auto& ins : body.code) {
        if (ins.il == offset && ins.op == 0x28 && !ins.constraint && !ins.tail) return ins.operand;
    }
    throw std::runtime_error("missing direct call at expected IL boundary");
}

// Verify local declarations on the Int32 path, including both leaves.
// Decoding does not determine whether a branch executes on this machine.
uint32_t inner(const Image& image, const Method& method, std::ostream& evidence) {
    // Same System.Linq.dll as docs/evidence/bcl-054/loads.csv. The offsets
    // and token expectations below are specific to this implementation.
    constexpr std::array<uint8_t, 32> linq_sha256{
        0x1c, 0x68, 0x86, 0xfb, 0x23, 0x9a, 0x6a, 0xf5, 0x9d, 0xa0, 0xdc, 0x15, 0x61, 0xd9, 0xf0, 0x10,
        0xe2, 0xe9, 0x83, 0xa1, 0xe8, 0x26, 0xd6, 0xe8, 0xf8, 0xa6, 0x1f, 0x7e, 0xa4, 0x2a, 0x3a, 0xf1};
    check(image.sha256 == linq_sha256, "unexpected System.Linq SHA256");
    const typed::Module module(image);
    const auto entry = decoded(module, method);
    check(method.il_size == 7 && entry.code.size() == 3 && entry.code.front().op == 0x02 &&
          entry.code.back().op == 0x2a, "unexpected Sum IL");
    struct Closure {
        typed::LinkedArguments arguments;
        typed::Function body;
    };
    const auto edge = [&](const typed::Function& caller, const typed::LinkedArguments& arguments,
                          uint32_t offset, uint32_t expected, const char* name, size_t arity) {
        const auto token = call_at(caller, offset);
        auto target = typed::local_i4_spec(module, *caller.method, token, arguments);
        check(target.image == &image && target.method && target.method->token == expected &&
              target.method->type == method.type && target.method->name == name && !target.inherited &&
              target.arguments.declaring.empty() && target.arguments.enum_types.empty() &&
              target.arguments.method == Bytes(arity, 8), "wrong local Sum closure");
        auto body = decoded(module, *target.method);
        evidence << "DECL " << std::hex << std::setfill('0') << std::setw(8) << caller.method->token
                 << " IL_" << std::setw(4) << offset << " " << token << " -> " << std::setw(8)
                 << target.method->token << " " << target.method->name
                 << (arity == 1 ? "<int>" : "<int,int>") << std::dec
                 << " decoded_instructions=" << body.code.size() << "\n";
        return Closure{std::move(target.arguments), std::move(body)};
    };
    const auto outer = edge(entry, {}, 1, 0x06000112, "Sum", 2);
    edge(outer.body, outer.arguments, 0xd, 0x06000062, "TryGetSpan", 1);
    const auto span = edge(outer.body, outer.arguments, 0x15, 0x06000113, "Sum", 2);
    // The adjacent specialization calls the same definition with Int64.
    const auto wide = call_at(span.body, 0x68);
    rejects(5, [&] { typed::local_i4_spec(module, *span.body.method, wide, span.arguments); });
    edge(span.body, span.arguments, 0x99, 0x06000114, "SumSignedIntegersVectorized", 1);
    return entry.code[1].operand;
}
}  // namespace

int main(int argc, char** argv) try {
    using namespace novaclr::metadata;
    check(argc == 6, "expected MemberRef, caller, Runtime, CoreLib, Linq");
    const auto token = static_cast<uint32_t>(std::stoul(argv[1], nullptr, 16));
    check((token >> 24) == 10, "expected MemberRef");
    novaclr::vm::loading::LoadContext context;
    std::vector<Bytes> images{read(argv[2]), read(argv[3]), read(argv[4])};
    const auto missing = context.load(images, leaves(images));
    rejects(5, [&] { context.describe_member(missing, token); });
    check(!context.unload(), "unload missing context");

    images.push_back(read(argv[5]));
    const auto& bytes = images.back();
    const auto linq = parse_image(bytes.data(), bytes.size());
    const auto caller = context.load(images, leaves(images));
    rejects(2, [&] { context.describe_member(missing, token); });
    const auto bound = context.describe_member(caller, token);
    const auto& method = linq.methods.at(0x10c);
    check(bound.type.assembly == linq.assembly_identity && bound.type.mvid == linq.mvid &&
          bound.token == method.token && method.type == "System.Linq.Enumerable" && method.name == "Sum" &&
          !bound.instantiation && (bound.flags & 0x17u) == 0x16u && !bound.impl_flags, "wrong Sum target");
    std::ostringstream evidence;
    const auto nested = inner(linq, method, evidence);

    check(!context.unload(), "unload");
    // Alter the source signature only. UInt32 is not interchangeable with Int32.
    const PeView pe(images.front());
    const Tables tables(pe);
    const auto sig = tables.blob(tables.get(10, token & 0xffffffu, 2));
    auto& element = images.front().at(sig.offset + sig.size - 1);
    check(element == 8, "expected IEnumerable<int>");
    element = 9;
    const auto wrong = context.load(images, leaves(images));
    rejects(4, [&] { context.describe_member(wrong, token); });
    check(!context.unload(), "unload altered caller");
    element = 8;
    const auto again = context.load(images, leaves(images));
    check(context.describe_member(again, token).token == bound.token, "recovery");
    check(!context.unload(), "final unload");
    std::cout << std::hex << "PASS MemberRef " << token << " -> " << bound.token
              << " IL_0001 " << nested << " -> 06000112<int,int>, declaration only\n"
              << evidence.str();
    return 0;
} catch (const novaclr::ir::Error& e) {
    std::cerr << e.status << " at " << std::hex << e.token << " IL_" << e.il_offset << " " << e.reason << "\n";
    return 1;
} catch (const novaclr::metadata::ParseError& e) {
    std::cerr << e.status << " at " << e.offset << " " << e.reason << "\n";
    return 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << "\n";
    return 1;
}
