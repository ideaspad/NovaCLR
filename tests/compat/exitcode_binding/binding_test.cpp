#include "metadata/member_ref.h"
#include "vm/loading/load_context.h"

#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace novaclr::metadata;
using namespace novaclr::vm::loading;

void require(bool value, const char* reason) {
    if (!value) {
        throw std::runtime_error(reason);
    }
}

template<class Action>
void expect_failure(int32_t status, Action action, const char* reason) {
    try {
        action();
    } catch (const ParseError& error) {
        if (error.status == status) {
            std::cerr << "reject\t" << reason << '\t' << error.status << '\n';
            return;
        }
        std::cerr << reason << " expected=" << status << '\n';
        throw;
    }
    throw std::runtime_error(reason);
}

std::string hex(uint32_t value, int width = 8) {
    std::ostringstream text;
    text << std::uppercase << std::hex << std::setw(width) << std::setfill('0') << value;
    return text.str();
}

std::string bytes(const uint8_t* data, size_t count) {
    constexpr char digits[] = "0123456789ABCDEF";
    std::string text;
    for (size_t i = 0; i < count; ++i) {
        text += digits[data[i] >> 4];
        text += digits[data[i] & 15u];
    }
    return text;
}

template<class Buffer>
std::string bytes(const Buffer& buffer) {
    return bytes(buffer.data(), buffer.size());
}

Image read_image(const char* path) {
    std::ifstream file(path, std::ios::binary);
    require(file.good(), "missing image");
    const std::vector<uint8_t> content(std::istreambuf_iterator<char>(file), {});
    return parse_image(content.data(), content.size());
}

struct Input {
    Image image;
    PeView pe;
    Tables tables;
    std::string identity;

    explicit Input(const char* path)
        : image(read_image(path)), pe(image.bytes), tables(pe), identity(token_identity(pe, tables)) {
        std::cout << "image\t" << identity << '\t' << bytes(image.mvid) << '\t' << bytes(image.sha256) << '\n';
    }
};

uint32_t find_forwarder(const Input& facade, const std::string& type) {
    const auto& rows = facade.tables;
    uint32_t match = 0;
    for (uint32_t i = 1; i <= rows.count(39); ++i) {
        if ((rows.get(39, i, 0) & 0x00200000u) == 0) {
            continue;
        }
        std::string full(rows.string(rows.get(39, i, 3)));
        full += '.';
        full += rows.string(rows.get(39, i, 2));
        if (full == type) {
            require(!match, "duplicate forwarder");
            match = i;
        }
    }
    require(match && (rows.get(39, match, 4) & 3u) == 1, "missing assembly forwarder");
    return match;
}

struct Site {
    uint32_t operand;
    MethodLocation definition;
    TypeHandle owner;
};

bool same_method(const MethodLocation& first, const MethodLocation& second) {
    return first.type.assembly == second.type.assembly && first.type.mvid == second.type.mvid &&
           first.type.type_rid == second.type.type_rid && first.token == second.token &&
           first.flags == second.flags && first.impl_flags == second.impl_flags &&
           first.signature == second.signature;
}

void recheck(const LoadContext& context, const AssemblyHandle& handle, const Site& site, const char* stage) {
    const auto fresh = context.describe_member(handle, site.operand);
    require(same_method(fresh, site.definition), stage);
    std::cerr << "recheck\t" << stage << '\t' << hex(site.operand) << '\t' << hex(fresh.token)
              << '\t' << bytes(fresh.signature) << '\n';
}

Site inspect(const LoadContext& context, const AssemblyHandle& source, const Input& caller,
             const std::string& name, uint32_t il, const Input& runtime, const Input& interop,
             const Input& core) {
    const Method* entry = nullptr;
    require(resolve_method(caller.image, "Entry", name, "i32(i32)", entry) == 0, "unknown caller");
    const ByteReader code(caller.image.bytes, {entry->il_offset, entry->il_size});
    require(code.read8(entry->il_offset + il) == 0x28, "expected call");
    const uint32_t operand = code.read32(entry->il_offset + il + 1);
    MemberIdentity ref;
    require(read_member_identity(caller.pe, caller.tables, operand, ref) == 0, "unreadable MemberRef");
    const auto parent = caller.tables.get(10, operand & 0xffffffu, 0) >> 3;
    const auto scope = caller.tables.get(1, parent, 0) >> 2;
    const auto& facade = ref.assembly == runtime.identity ? runtime : interop;
    require(ref.assembly == facade.identity, "wrong facade scope");
    const auto forwarder = find_forwarder(facade, ref.type);
    const auto destination = facade.tables.get(39, forwarder, 4) >> 2;
    const auto target = read_assembly_ref(facade.pe, facade.tables, destination);
    require(target == core.identity, "wrong forwarder target");

    // Resolve first by full MemberRef, then independently follow both actual AssemblyRef edges.
    const auto binding = context.describe_member(source, operand);
    const auto facade_handle = context.dependency(source, scope);
    const auto core_handle = context.dependency(facade_handle, destination);
    const auto owner = context.resolve(core_handle, ref.type);
    const auto forwarded = context.resolve(facade_handle, ref.type);
    require(context.same_type(owner, context, forwarded), "forwarding did not preserve type identity");
    for (const auto& handle : {forwarded, owner}) {
        const auto type = context.describe(handle);
        require(type.assembly == core.image.assembly_identity && type.mvid == core.image.mvid &&
                type.assembly == binding.type.assembly && type.mvid == binding.type.mvid &&
                type.type_rid == binding.type.type_rid, "inconsistent type binding");
    }
    require((binding.token >> 24) == 6, "expected a MethodDef");
    const auto& definition = core.image.methods.at((binding.token & 0xffffffu) - 1);
    require(definition.type == ref.type && definition.name == ref.name && definition.token == binding.token &&
            !definition.rva && !definition.il_size && definition.impl_flags == 0x1000 &&
            definition.flags == binding.flags && definition.impl_flags == binding.impl_flags &&
            ref.signature == binding.signature &&
            bytes(core.image.bytes.data() + definition.signature_offset, definition.signature_size) ==
                bytes(binding.signature), "wrong InternalCall definition");
    std::cout << "site\t" << caller.image.assembly_name << '\t' << name << '\t' << hex(entry->token) << '\t'
              << bytes(caller.image.bytes.data() + entry->signature_offset, entry->signature_size)
              << "\tIL_" << hex(il, 4) << '\t' << hex(operand) << '\t' << hex(0x01000000u | parent) << '\t'
              << hex(0x23000000u | scope) << '\t' << ref.assembly << '\t' << ref.type << '\t' << ref.name
              << '\t' << bytes(ref.signature) << '\t' << hex(0x27000000u | forwarder) << '\t'
              << hex(0x23000000u | destination) << '\t' << target << '\t' << hex(0x02000000u | binding.type.type_rid)
              << '\t' << hex(binding.token) << '\t' << bytes(binding.signature) << '\t' << hex(binding.flags, 4)
              << '\t' << hex(binding.impl_flags, 4) << '\t' << bytes(binding.type.mvid) << '\n';
    return {operand, binding, owner};
}

void verify(char** argv) {
    const Input original(argv[1]), renamed(argv[2]), runtime(argv[3]), interop(argv[4]), core(argv[5]);
    std::ifstream leaves(argv[6]);
    std::vector<std::string> platform;
    for (std::string line; std::getline(leaves, line);) {
        platform.push_back(line);
    }
    require(leaves.eof(), "cannot read platform identities");
    LoadContext left, right;
    expect_failure(4, [&] {
        left.load({original.image.bytes, runtime.image.bytes, interop.image.bytes}, platform);
    }, "missing CoreLib");

    const auto a = left.load({original.image.bytes, runtime.image.bytes, interop.image.bytes, core.image.bytes},
                             platform);
    const auto b = right.load({renamed.image.bytes, core.image.bytes, interop.image.bytes, runtime.image.bytes},
                              platform);
    std::vector<Site> sites;
    for (int i = 7; i < 15; ++i) {
        std::istringstream request(argv[i]);
        std::string index, name, offset;
        std::getline(request, index, ',');
        std::getline(request, name, ',');
        std::getline(request, offset);
        const bool first = index == "0";
        require(first || index == "1", "unknown caller index");
        const auto il = static_cast<uint32_t>(std::stoul(offset));
        sites.push_back(inspect(first ? left : right, first ? a : b, first ? original : renamed, name, il,
                                runtime, interop, core));
    }

    const auto& one = sites.front();
    const auto& two = sites.back();
    require(one.operand != two.operand && same_method(one.definition, two.definition),
            "expected two references to one getter");
    for (size_t i = 0; i < 4; ++i) {
        const auto& first = sites[i];
        const auto& second = sites[i + 4];
        require(first.operand == second.operand && first.definition.token != second.definition.token,
                "same MemberRef row must resolve relative to its source");
        require(same_method(first.definition, sites[7 - i].definition),
                "the reversed caller must bind the same full definition");
        // Each test context explicitly owns a private image. Equal metadata
        // does not authorize reuse of the other context's runtime handles.
        require(!left.same_type(first.owner, right, sites[7 - i].owner),
                "distinct loads of the same image must remain isolated");
    }
    expect_failure(2, [&] { left.describe_member(b, one.operand); }, "foreign handle in first context");
    expect_failure(2, [&] { right.describe_member(a, two.operand); }, "foreign handle in second context");
    for (const auto invalid : {one.definition.token, 0x0a000000u, 0x0affffffu}) {
        const auto reason = "invalid MemberRef " + hex(invalid);
        expect_failure(2, [&] { left.describe_member(a, invalid); }, reason.c_str());
    }
    for (size_t i = 0; i < 4; ++i) {
        recheck(left, a, sites[i], "original after rejection");
    }
    require(left.unload() == 0, "first unload");
    expect_failure(2, [&] { left.describe_member(a, one.operand); }, "stale handle");
    for (size_t i = 4; i < sites.size(); ++i) {
        recheck(right, b, sites[i], "surviving context");
    }

    // An explicit platform identity does not supply a method definition.
    auto missing = platform;
    missing.push_back(core.identity);
    const auto no_core = left.load({original.image.bytes, runtime.image.bytes, interop.image.bytes}, missing);
    expect_failure(4, [&] { left.describe_member(no_core, one.operand); }, "unresolved forwarder target");
    require(left.unload() == 0, "unload missing target");
    missing.push_back(runtime.identity);
    missing.push_back(interop.identity);
    const auto no_facade = left.load({original.image.bytes}, missing);
    expect_failure(5, [&] { left.describe_member(no_facade, one.operand); }, "platform-only reference");
    require(left.unload() == 0, "unload platform-only");

    const auto again = left.load({renamed.image.bytes, runtime.image.bytes, interop.image.bytes, core.image.bytes},
                                 platform);
    expect_failure(2, [&] { left.describe_member(a, one.operand); }, "old generation after reload");
    expect_failure(2, [&] { left.describe_member(no_core, one.operand); }, "old forwarder generation");
    expect_failure(2, [&] { left.describe_member(no_facade, one.operand); }, "old platform generation");
    expect_failure(2, [&] { left.describe_member(b, two.operand); }, "foreign handle with identical images");
    for (size_t i = 4; i < sites.size(); ++i) {
        recheck(left, again, sites[i], "reloaded context");
    }
    require(left.unload() == 0 && right.unload() == 0, "final unload");
    std::cerr << "PASS absent dependency, foreign handles, invalid tokens, stale generations, "
                 "unresolved forwarder, platform leaf and reload\n";
}

}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 15, "need five images, platform list and eight call sites");
        verify(argv);
        return 0;
    } catch (const ParseError& error) {
        std::cerr << "status=" << error.status << " file_offset=" << error.offset << ' ' << error.reason << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
    }
    return 1;
}
