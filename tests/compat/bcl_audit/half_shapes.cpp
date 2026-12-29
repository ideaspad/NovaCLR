// Compare original direct and constrained MethodSpecs over scalar ABI v1.
#include <novaclr.h>
#include "vm/typed/linked_conversion_callsite.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr::metadata;
namespace typed = novaclr::vm::typed;
using Bytes = std::vector<uint8_t>;
constexpr uint32_t mask = 0xffffff;
constexpr int32_t sentinel = -9754217;

void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

Image load(const char* file) {
    std::ifstream input(file, std::ios::binary);
    check(input.good(), "missing PE");
    const Bytes data{std::istreambuf_iterator<char>(input), {}};
    return parse_image(data.data(), data.size());
}

template<class T>
T read(std::istream& stream) {
    T value;
    check(static_cast<bool>(stream.read(reinterpret_cast<char*>(&value), sizeof(value))), "short oracle");
    return value;
}

std::string diagnostic() {
    char message[2048]{};
    uint32_t size = 0;
    check(!novaclr_diagnostic(message, sizeof(message), &size), "diagnostic");
    return message;
}

struct Context {
    uint64_t id = 0, user = 0;
    Context() { check(!novaclr_create(NOVACLR_ABI_V1, &id) && id, "create"); }
    ~Context() { novaclr_destroy(id); }
    uint64_t add(const Bytes& bytes) const {
        uint64_t token = 0;
        check(!novaclr_load(id, bytes.data(), static_cast<uint32_t>(bytes.size()), &token) && token, "load");
        return token;
    }
    uint64_t resolve(const std::string& name) const {
        uint64_t method = 0;
        check(!novaclr_resolve(id, user, "HalfShapes", name.c_str(), "i32(i32)", &method) && method, "resolve");
        return method;
    }
    int32_t invoke(uint64_t method, int32_t x, int32_t status = 0) const {
        int32_t output = sentinel;
        const auto code = novaclr_invoke_i32(id, method, &x, 1, &output);
        if (code != status) {
            std::cerr << "input=" << x << " status=" << code << " expected=" << status
                      << " " << diagnostic() << '\n';
        }
        check(code == status && (!code || output == sentinel), "wrong status or failure publication");
        return output;
    }
};

#ifdef NOVACLR_BCL_AUDIT
struct Audit {
    const Image* app = nullptr;
    const Image* core = nullptr;
    uint32_t expected = 0, caller = 0, il = 0, raw = 0;
    bool constrained = false, active = false;
    uint32_t calls = 0, returned = 0, unwound = 0, throws = 0, fields = 0;
} audit;

extern "C" void priority_trace(const char*, const char*, uint32_t, uint32_t, uint32_t, uint32_t) {}
extern "C" void priority_managed(const uint8_t*, uint32_t, uint32_t, uint32_t,
                                 const uint8_t*, uint32_t, const char*, const char*) {}
extern "C" void priority_linked(const uint8_t* from, uint32_t caller, uint32_t il, uint32_t raw,
                                const uint8_t* to, uint32_t callee, const char* type, const char* method,
                                const char* event) {
    if (!audit.app) return;
    const std::string_view name(method), owner(type), stage(event);
    check(!std::memcmp(to, audit.core->sha256.data(), 32), "wrong CoreLib digest");
    if (std::memcmp(from, audit.app->sha256.data(), 32)) {
        check(!std::memcmp(from, audit.core->sha256.data(), 32), "wrong nested source");
        if (!audit.active) return;  // Outer SingleToInt32Bits observation.
        if (stage == "enter" && owner == "System.BitConverter" && name == "HalfToInt16Bits") ++audit.fields;
        if (stage == "throw") {
            check(caller == callee && !raw && owner == "System.Half" && name == "op_CheckedExplicit",
                  "wrong overflow origin");
            ++audit.throws;
        }
        return;
    }
    if (name == "SingleToInt32Bits" && owner == "System.BitConverter") {
        check(!audit.active && audit.returned && raw >> 24 == 10, "wrong outer observation");
        return;
    }
    const auto& source = audit.app->methods.at((caller & mask) - 1);
    const auto& target = audit.core->methods.at((callee & mask) - 1);
    check(raw >> 24 == 43 && callee == audit.expected && target.type == owner && target.name == name &&
          name.find("Create") == 0 && il + 5 <= source.il_size, "wrong physical target or raw token");
    auto at = source.il_offset + il;
    const auto& bytes = audit.app->bytes;
    const bool prefix = bytes.at(at) == 0xfe;
    if (prefix) {
        check(il + 11 <= source.il_size && bytes.at(at + 1) == 0x16 &&
              bytes.at(at + 5) == 27, "wrong constrained prefix");
        at += 6;
    }
    check(prefix == audit.constrained && bytes.at(at) == 0x28 &&
          !std::memcmp(bytes.data() + at + 1, &raw, sizeof(raw)), "lost callsite identity");
    if (stage == "enter") {
        check(!audit.active, "overlapping outer edges");
        audit.caller = caller;
        audit.il = il;
        audit.raw = raw;
        audit.active = true;
        ++audit.calls;
    } else {
        check(audit.active && audit.caller == caller && audit.il == il && audit.raw == raw &&
              (stage == "unwind" || stage == "return"), "wrong return identity");
        audit.active = false;
        if (stage == "return") ++audit.returned;
        else ++audit.unwound;
    }
}
#endif

void rows(const Image& app, const Image& runtime, const Image& core, const char* oracle) {
    Context ctx;
    ctx.user = ctx.add(app.bytes);
    ctx.add(runtime.bytes);
    ctx.add(core.bytes);
    std::ifstream stream(oracle);
    std::string name, answer, prior;
    uint32_t root, target;
    int32_t input;
    uint64_t method = 0;
    unsigned lines = 0, errors = 0;
    std::set<std::pair<std::string, int32_t>> seen;
    std::set<std::string> roots;
    while (stream >> name >> root >> target >> input >> answer) {
        check(seen.emplace(name, input).second && app.methods.at((root & mask) - 1).name == name &&
              core.methods.at((target & mask) - 1).name.find("Create") == 0, "wrong oracle");
        if (name != prior) {
            roots.insert(name);
            method = ctx.resolve(name);
            prior = name;
        }
#ifdef NOVACLR_BCL_AUDIT
        audit = {};
        audit.app = &app;
        audit.core = &core;
        audit.expected = target;
        audit.constrained = name.find("Direct") != 0 && name != "ViaMethod" && name != "ViaDirectType" &&
                            name != "Separate";
#endif
        const bool failed = answer == "overflow";
        const auto actual = ctx.invoke(method, input, failed ? 6 : 0);
        if (failed) {
            const auto text = diagnostic();
            check(text.find("System.OverflowException") != text.npos && text.find("HalfShapes.dll!") != text.npos &&
                  text.find("System.Private.CoreLib.dll!System.Half.op_CheckedExplicit") != text.npos,
                  "missing Half overflow diagnostic");
            ++errors;
        } else if (actual != std::stoi(answer)) {
            std::cerr << name << '(' << input << ") expected " << answer << " actual " << actual << '\n';
            throw std::runtime_error("Half result");
        }
#ifdef NOVACLR_BCL_AUDIT
        const bool caught = name == "Caught" && actual == -343;
        const bool second = (name == "Separate" || name == "SeparateGeneric") && !failed;
        check(!audit.active && audit.calls == 1 + unsigned(second) && audit.returned + audit.unwound == audit.calls &&
              audit.throws == unsigned(failed || caught) && audit.throws == audit.unwound &&
              audit.fields == unsigned(name != "StrictControl"), "wrong Half/body observation");
        audit.app = nullptr;
#endif
        ++lines;
    }
    check(stream.eof() && lines == 640 && roots.size() == 20 && errors, "incomplete reference");
    std::cout << "PASS roots=" << roots.size() << " inputs=" << lines << " overflow=" << errors
              << " controls=ok\n";
}

void controls(const Image& app, const Image& runtime, const Image& core) {
    for (bool facade_first : {false, true}) {
        Context ctx;
        ctx.user = ctx.add(app.bytes);
        ctx.add(facade_first ? runtime.bytes : core.bytes);
        const auto direct = ctx.resolve("Direct");
        const auto both = ctx.resolve("AsBoth");
        ctx.invoke(direct, 0x3c00, 5);
        ctx.invoke(both, 0x3c00, 5);
        ctx.add(facade_first ? core.bytes : runtime.bytes);
        check(ctx.invoke(direct, 0x3c00) == 1 && ctx.invoke(both, 0x3c00) == 1, "dependency retry");
    }
    const auto rejected = [&](const Bytes& user, const Bytes& image, const char* method, int code) {
        Context ctx;
        ctx.add(image);
        ctx.add(runtime.bytes);
        ctx.user = ctx.add(user);
        ctx.invoke(ctx.resolve(method), 0x3c00, code);
    };
    const typed::Module module(app);
    const auto& t = module.tables;
    uint32_t direct = 0, both = 0, strict = 0;
    size_t bits = 0;
    const Method* apply = nullptr;
    uint32_t apply_operand = 0;
    for (const auto& method : app.methods) {
        if (method.type != "HalfShapes" || (method.name != "AsBoth" && method.name != "StrictControl" &&
            method.name != "Apply" && method.name != "Direct")) continue;
        typed::Function fn;
        fn.method = &method;
        typed::decode(module, fn);
        for (const auto& ins : fn.code) {
            if (ins.op != 0x28) continue;
            if (method.name == "Direct" && ins.operand >> 24 == 6) bits = method.il_offset + ins.il;
            if (ins.operand >> 24 != 43) continue;
            if (method.name == "AsBoth") both = ins.operand;
            if (method.name == "StrictControl") strict = ins.operand;
            if (method.name == "Direct") direct = ins.operand;
            if (method.name == "Apply") {
                apply = &method;
                apply_operand = ins.operand;
            }
        }
    }
    check(bits && direct && both && strict && apply && apply_operand, "missing MethodSpec controls");
    auto user = app.bytes;
    std::fill_n(user.data() + bits, 5, uint8_t{});
    rejected(user, core.bytes, "Direct", 3);  // I4 is not a Half on the evaluation stack.
    const auto reference = t.blob(t.get(43, direct & mask, 1));
    check(reference.size >= 4 && app.bytes.at(reference.offset + 2) == uint8_t(ElementType::ValueType),
          "expected direct value argument");
    user = app.bytes;
    user.at(reference.offset + 2) = uint8_t(ElementType::Class);
    rejected(user, core.bytes, "Direct", 5);

    // Preserve the argument blob and signature but strengthen the source
    // constraint to IBinaryInteger<S>. Half cannot satisfy that interface.
    user = app.bytes;
    const auto replacement = t.get(43, strict & mask, 0);
    const auto width = t.offset(43, both & mask, 1) - t.offset(43, both & mask, 0);
    check((width == 2 || width == 4) && !(replacement & 1u) && !(t.get(43, both & mask, 0) & 1u),
          "expected local method definitions");
    std::memcpy(user.data() + t.offset(43, both & mask, 0), &replacement, width);
    rejected(user, core.bytes, "AsBoth", 5);

    // The primitive owner has a self-referential private CoreLib interface.
    // A different argument must fail unless that type really implements it.
    const typed::Module actual(core);
    const auto& tables = actual.tables;
    size_t position = 0;
    for (uint32_t row = 1; row <= tables.count(9); ++row) {
        const auto owner = tables.get(9, row, 0);
        const auto iface = tables.get(9, row, 1);
        if ((iface & 3u) != 2 || tables.string(tables.get(2, owner, 1)) != "Int32" ||
            tables.string(tables.get(2, owner, 2)) != "System") continue;
        const auto node = read_type_spec(actual.pe, tables, 0x1b000000u | (iface >> 2), {}).type;
        if (node.kind != ElementType::GenericInst || node.children.size() != 2 ||
            node.children.front().type_token >> 24 != 2 || node.children.back().kind != ElementType::I4) continue;
        const auto type = node.children.front().type_token & mask;
        if (tables.string(tables.get(2, type, 1)) == "IBinaryIntegerParseAndFormatInfo`1")
            position = node.children.back().file_offset;
    }
    check(position && core.bytes.at(position) == uint8_t(ElementType::I4), "missing primitive self constraint");
    auto image = core.bytes;
    image.at(position) = uint8_t(ElementType::R4);
    rejected(app.bytes, image, "Direct", 5);

    const typed::Module platform(runtime);
    AssemblyCatalog catalog;
    catalog.add(module.pe, module.tables, &app);
    catalog.add(platform.pe, platform.tables, &runtime);
    catalog.add_view(actual.pe, actual.tables);
    const auto spec = read_method_spec(module.pe, t, both, {});
    const auto token = spec.arguments.at(0).type_token;
    const auto tag = uint8_t(ElementType::ValueType);
    const auto i4 = uint8_t(ElementType::I4);
    const typed::LinkedArguments args{{}, {tag, i4}, {{&app, token}, {}}};
    const auto resolve = [&](const typed::LinkedArguments& slots) {
        return typed::linked_method_spec(module, *apply, apply_operand, slots, catalog);
    };
    const auto slot = resolve(args);
    check(slot.arguments_from_source && slot.arguments.size() == 1 && slot.arguments.front().type_token == token,
          "lost Half source token");
    const auto invalid = [&](typed::LinkedArguments slots) {
        try {
            (void)resolve(slots);
        } catch (const ParseError& error) {
            check(error.status == 3 || error.status == 5, "wrong origin failure");
            return;
        }
        throw std::runtime_error("accepted invalid caller slot");
    };
    auto bad = args;
    bad.enum_types[0].image = &core;
    invalid(bad);
    bad = args;
    bad.enum_types.clear();
    invalid(bad);
    bad = args;
    bad.method[0] = uint8_t(ElementType::U2);
    invalid(bad);
    bad = args;
    bad.enum_types[1] = bad.enum_types[0];
    invalid(bad);
}
}  // namespace

int main(int argc, char** argv) try {
    check(argc == 5, "expected app, System.Runtime, CoreLib and oracle");
    const auto app = load(argv[1]), runtime = load(argv[2]), core = load(argv[3]);
    controls(app, runtime, core);
    rows(app, runtime, core, argv[4]);
    return 0;
} catch (const ParseError& error) {
    std::cerr << "metadata at " << error.offset << ": " << error.reason << '\n';
    return 1;
} catch (const novaclr::ir::Error& error) {
    std::cerr << "IL at " << error.il_offset << ": " << error.reason << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
