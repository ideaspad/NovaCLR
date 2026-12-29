#include "metadata/member_ref.h"
#include "vm/loading/load_context.h"

#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {

using namespace novaclr::metadata;
using namespace novaclr::vm::loading;

void require(bool ok, const char* why) {
    if (!ok) throw std::runtime_error(why);
}

template<class Action>
void reject(int status, Action action) {
    try {
        action();
    } catch (const ParseError& error) {
        if (error.status == status) return;
        throw;
    }
    throw std::runtime_error("unexpected successful lookup");
}

template<class Bytes>
std::string hex(const Bytes& values) {
    const char* digits = "0123456789ABCDEF";
    std::string result;
    for (auto byte : values) {
        result += digits[byte >> 4];
        result += digits[byte & 15];
    }
    return result;
}

Image read(const char* path) {
    std::ifstream file(path, std::ios::binary);
    require(file.good(), "missing input");
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>(file), {});
    return parse_image(bytes.data(), bytes.size());
}

uint32_t operand(const Image& image, std::string_view name) {
    for (const auto& method : image.methods) {
        if (method.type != "Entry" || method.name != name) continue;
        const ByteReader body(image.bytes, {method.il_offset, method.il_size});
        require(body.read8(method.il_offset) == 0x28, "expected call");
        const auto token = body.read32(method.il_offset + 1);
        require(token >> 24 == 43, "expected MethodSpec");
        return token;
    }
    throw std::runtime_error("missing wrapper");
}

MethodLocation inspect(const LoadContext& context, const AssemblyHandle& caller, const Image& image,
                       const Image& core, std::string_view name, bool report) {
    const auto token = operand(image, name);
    const auto result = context.describe_member(caller, token);
    const auto& closed = result.instantiation.value();
    require(result.type.assembly == core.assembly_identity && result.type.mvid == core.mvid &&
            closed.declaring_arguments.empty() && closed.arguments.size() == 1, "wrong generic target");
    const PeView pe(image.bytes);
    const Tables tables(pe);
    const auto member = read_method_spec(pe, tables, token).method_token;
    const auto open = context.describe_member(caller, member);
    require(!open.instantiation && open.token == result.token && open.signature == result.signature &&
            open.type.mvid == result.type.mvid, "inconsistent open declaration");
    const auto ref = tables.get(10, member & 0xffffff, 0);
    require((ref & 7) == 1, "expected TypeRef");
    const auto scope = tables.get(1, ref >> 3, 0);
    require((scope & 3) == 2, "expected AssemblyRef");
    const auto runtime = context.dependency(caller, scope >> 2);
    require(context.same_type(closed.declaring_type, context, context.resolve(runtime, "System.Array")),
            "wrong forwarded owner");
    const auto kind = closed.arguments.front().kind;
    std::string argument;
    if (kind == ElementType::I4 || kind == ElementType::I8) {
        require(closed.named_types.empty(), "unexpected named argument");
        argument = kind == ElementType::I4 ? "System.Int32" : "System.Int64";
    } else {
        require(closed.named_types.size() == 1 &&
                (kind == ElementType::Class || kind == ElementType::ValueType), "invalid type argument");
        const bool local = kind == ElementType::Class;
        argument = local ? "Marker" : "System.DateTime";
        const auto expected = context.resolve(local ? caller : runtime, argument);
        require(context.same_type(expected, context, closed.named_types.front()), "wrong argument identity");
    }
    if (report) {
        std::cout << name << '\t' << token << '\t' << (0x02000000u | result.type.type_rid) << '\t'
                  << result.token << '\t' << hex(result.type.mvid) << '\t' << hex(result.signature)
                  << '\t' << argument << '\n';
    }
    return result;
}

void shared_generations(const Image& image, const Image& facade, const Image& core,
                        const std::vector<std::string>& platform) {
    // Both consumers load identical caller bytes. Only the facade and its
    // forwarded CoreLib are shared; a caller-local Marker must remain private.
    LoadContext provider;
    auto grant = provider.load({facade.bytes, core.bytes}, platform);
    const auto owner = provider.resolve(grant, "System.Array");
    const auto date = provider.resolve(grant, "System.DateTime");
    LoadEvents events;
    unsigned requests = 0;
    events.resolving.emplace_back([&](const ResolutionRequest& request) {
        require(request.assembly.find("System.Runtime, ") == 0, "wrong shared facade");
        ++requests;
        return Resolution{ResolutionDecision::Share, {}, grant};
    });
    LoadContext survivor(events), active(events);
    const auto a = survivor.load({image.bytes}, platform);
    const auto b = active.load({image.bytes}, platform);
    const auto local = inspect(survivor, a, image, core, "Local", false).instantiation.value();
    const auto foreign = inspect(survivor, a, image, core, "Foreign", false).instantiation.value();
    const auto peer = inspect(active, b, image, core, "Local", false).instantiation.value();
    const auto shared = inspect(active, b, image, core, "Foreign", false).instantiation.value();
    require(requests == 2 && provider.same_type(owner, survivor, local.declaring_type) &&
            provider.same_type(date, active, shared.named_types.front()) &&
            survivor.same_type(local.declaring_type, active, peer.declaring_type) &&
            survivor.same_type(foreign.named_types.front(), active, shared.named_types.front()) &&
            !survivor.same_type(local.named_types.front(), active, peer.named_types.front()),
            "shared framework or private caller identity mismatch");
    const auto token = operand(image, "Local");
    reject(2, [&] { survivor.describe_member(b, token); });
    reject(2, [&] { survivor.describe(shared.named_types.front()); });
    require(active.unload() == 0 && provider.unload() == 0, "unload shared generations");

    // The survivor still owns the old closure. An expired provider grant
    // cannot be used to acquire it, even after reloading the same bytes.
    const auto replacement = provider.load({facade.bytes, core.bytes}, platform);
    reject(2, [&] { active.load({image.bytes}, platform); });
    grant = replacement;
    const auto fresh = active.load({image.bytes}, platform);
    reject(2, [&] { provider.describe(owner); });
    reject(2, [&] { active.describe_member(b, token); });
    reject(2, [&] { active.describe(peer.declaring_type); });
    reject(2, [&] { active.describe(peer.named_types.front()); });
    reject(2, [&] { active.describe(shared.named_types.front()); });
    const auto retained = inspect(survivor, a, image, core, "Foreign", false).instantiation.value();
    const auto current = inspect(active, fresh, image, core, "Foreign", false).instantiation.value();
    const auto marker = inspect(active, fresh, image, core, "Local", false).instantiation.value();
    require(requests == 4 && survivor.same_type(foreign.named_types.front(), survivor, retained.named_types.front()) &&
            survivor.same_type(local.declaring_type, survivor, retained.declaring_type) &&
            !survivor.same_type(retained.declaring_type, active, current.declaring_type) &&
            !survivor.same_type(retained.named_types.front(), active, current.named_types.front()) &&
            !survivor.same_type(local.named_types.front(), active, marker.named_types.front()) &&
            provider.same_type(provider.resolve(grant, "System.DateTime"), active, current.named_types.front()),
            "old and new generations crossed");
    require(survivor.unload() == 0 && active.unload() == 0 && provider.unload() == 0,
            "final shared unload");
}

void verify(char** argv) {
    const auto first = read(argv[1]), second = read(argv[2]), facade = read(argv[3]), core = read(argv[4]);
    std::ifstream file(argv[5]);
    std::vector<std::string> platform;
    for (std::string line; std::getline(file, line);) platform.push_back(line);
    require(file.eof(), "missing platform list");
    const auto token = operand(first, "Narrow");
    require(token == operand(second, "Wide"), "expected token collision");
    LoadContext left, right;
    reject(4, [&] { left.load({first.bytes, facade.bytes}, platform); });
    auto leaves = platform;
    const PeView pe(core.bytes);
    leaves.push_back(token_identity(pe, Tables(pe)));
    const auto missing = left.load({first.bytes, facade.bytes}, leaves);
    reject(4, [&] { left.describe_member(missing, token); });
    require(left.unload() == 0, "unload missing dependency");
    const auto a = left.load({first.bytes, facade.bytes, core.bytes}, platform);
    const auto b = right.load({second.bytes, core.bytes, facade.bytes}, platform);
    reject(2, [&] { left.describe_member(missing, token); });
    reject(2, [&] { left.describe_member(b, token); });
    reject(2, [&] { right.describe_member(a, token); });
    reject(2, [&] { left.describe_member(a, 0x2b000000u); });
    reject(2, [&] { left.describe_member(a, 0x2bffffffu); });
    reject(3, [&] { left.describe_member(a, operand(first, "Open")); });
    for (const auto* name : {"Narrow", "Wide", "Local", "Foreign"})
        inspect(left, a, first, core, name, true);
    for (const auto* name : {"Narrow", "Wide", "Local", "Foreign"})
        inspect(right, b, second, core, name, true);
    const auto one = inspect(left, a, first, core, "Local", false);
    const auto two = inspect(right, b, second, core, "Local", false);
    require(!left.same_type(one.instantiation->declaring_type, right, two.instantiation->declaring_type) &&
            !left.same_type(one.instantiation->named_types.front(), right, two.instantiation->named_types.front()),
            "independent loads shared a definition");
    require(left.unload() == 0, "unload");
    const auto again = left.load({first.bytes, core.bytes, facade.bytes}, platform);
    reject(2, [&] { left.describe_member(a, token); });
    reject(2, [&] { left.describe(one.instantiation->declaring_type); });
    reject(2, [&] { left.describe(one.instantiation->named_types.front()); });
    inspect(left, again, first, core, "Narrow", false);
    inspect(right, b, second, core, "Wide", false);
    require(left.unload() == 0 && right.unload() == 0, "final unload");
    shared_generations(first, facade, core, platform);
}

}  // namespace

int main(int argc, char** argv) try {
    require(argc == 6, "need two callers, System.Runtime, CoreLib and platform list");
    verify(argv);
    return 0;
} catch (const ParseError& error) {
    std::cerr << "status=" << error.status << " offset=" << error.offset << ' ' << error.reason << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
