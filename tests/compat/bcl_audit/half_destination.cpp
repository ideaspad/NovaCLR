// Compare the raw Half result from original CoreLib IL with the .NET oracle.
#include <novaclr.h>
#include "vm/typed/linked_conversion.h"
#include "vm/typed/module_index.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr::metadata;
using Bytes = std::vector<uint8_t>;
constexpr int32_t sentinel = -971993;
constexpr std::array<std::string_view, 3> modes{{"Checked", "Saturating", "Truncating"}};

void check(bool ok, const char* why) {
    if (!ok) throw std::runtime_error(why);
}

Image load(const char* file) {
    std::ifstream stream(file, std::ios::binary);
    check(stream.good(), "missing PE");
    const Bytes bytes{std::istreambuf_iterator<char>(stream), {}};
    return parse_image(bytes.data(), bytes.size());
}

std::string diagnostic() {
    char message[2048]{};
    uint32_t size = 0;
    check(!novaclr_diagnostic(message, sizeof(message), &size), "diagnostic");
    return message;
}

struct Context {
    uint64_t id = 0, app = 0;
    explicit Context(const Bytes& user) {
        check(!novaclr_create(NOVACLR_ABI_V1, &id) && id, "create");
        app = add(user);
    }
    ~Context() { novaclr_destroy(id); }
    uint64_t add(const Bytes& input) const {
        uint64_t token = 0;
        check(!novaclr_load(id, input.data(), static_cast<uint32_t>(input.size()), &token) && token, "load");
        return token;
    }
    uint64_t resolve(const std::string& name) const {
        uint64_t method = 0;
        check(!novaclr_resolve(id, app, "HalfDestination", name.c_str(), "i32(i32)", &method) &&
              method, "resolve");
        return method;
    }
    int32_t run(uint64_t method, int32_t input, int32_t status = 0) const {
        int32_t output = sentinel;
        const auto actual = novaclr_invoke_i32(id, method, &input, 1, &output);
        if (actual != status) {
            std::cerr << "status=" << actual << " expected=" << status << " input=" << input
                      << " output=" << output << ' ' << diagnostic() << '\n';
        }
        check(actual == status && (!actual || output == sentinel), "unexpected invocation status or publication");
        return output;
    }
};

#ifdef NOVACLR_BCL_AUDIT
struct Audit {
    const Image* app = nullptr;
    const Image* core = nullptr;
    std::string expected;
    std::vector<std::array<uint32_t, 4>> edges;
    unsigned entered = 0, returned = 0, helper = 0, operators = 0, ctor = 0, bits = 0, service = 0;
    unsigned abs = 0, min = 0, max = 0, nan = 0;
} audit;

extern "C" void priority_trace(const char*, const char*, uint32_t, uint32_t, uint32_t, uint32_t) {}
extern "C" void priority_managed(const uint8_t*, uint32_t, uint32_t, uint32_t,
                                 const uint8_t*, uint32_t, const char*, const char*) {}

extern "C" void priority_linked(const uint8_t* from, uint32_t caller, uint32_t il, uint32_t raw,
                                const uint8_t* to, uint32_t callee, const char* type, const char* member,
                                const char* event) {
    if (!audit.app) return;
    const std::string_view owner(type), name(member), stage(event);
    const bool outer = !std::memcmp(from, audit.app->sha256.data(), 32);
    if (outer && owner == "System.BitConverter") return;
    if (!outer && audit.edges.empty()) return;
    const auto& source = outer ? *audit.app : *audit.core;
    const auto& method = source.methods.at((caller & 0xffffffu) - 1);
    const auto& target = audit.core->methods.at((callee & 0xffffffu) - 1);
    check(!std::memcmp(to, audit.core->sha256.data(), 32) &&
          !std::memcmp(from, source.sha256.data(), 32) && method.token == caller && target.token == callee &&
          owner == target.type && name == target.name, "wrong linked image or method");
    const auto at = method.il_offset + il;
    check(il + 5 <= method.il_size && (source.bytes.at(at) == 0x28 || source.bytes.at(at) == 0x73) &&
          !std::memcmp(source.bytes.data() + at + 1, &raw, sizeof(raw)), "wrong call instruction");
    if (outer) {
        check(owner == "System.Half" && name == audit.expected && raw >> 24 == 43, "wrong original MethodSpec");
    }
    if (stage == "service") {
        check(owner == "System.Runtime.CompilerServices.Unsafe" && name == "BitCast" &&
              raw >> 24 == 43, "unexpected runtime service");
        ++audit.service;
        return;
    }
    const std::array<uint32_t, 4> key{{caller, il, raw, callee}};
    if (stage == "return") {
        check(!audit.edges.empty() && audit.edges.back() == key, "wrong return edge");
        audit.edges.pop_back();
        if (outer) ++audit.returned;
        return;
    }
    check(stage == "enter", "unexpected linked stage");
    audit.edges.push_back(key);
    if (outer) ++audit.entered;
    if (owner == "System.Half") {
        if (name == "TryConvertFrom") ++audit.helper;
        if (name == "op_Explicit") ++audit.operators;
        if (name == ".ctor") {
            check(source.bytes.at(at) == 0x73, "missing newobj");
            ++audit.ctor;
        }
    } else if (owner == "System.Single") {
        if (name == "Abs") ++audit.abs;
        if (name == "Min") ++audit.min;
        if (name == "Max") ++audit.max;
        if (name == "IsNaN") ++audit.nan;
    } else if (owner == "System.BitConverter" && name == "UInt16BitsToHalf") ++audit.bits;
}
#endif

void path(const Context& ctx, const Image& app, const Image& core) {
    for (const auto mode : modes) {
        for (const bool single : {true, false}) {
            const auto name = std::string(single ? "Single" : "Int") + std::string(mode);
            const auto method = ctx.resolve(name);
#ifdef NOVACLR_BCL_AUDIT
            audit = {};
            audit.app = &app;
            audit.core = &core;
            audit.expected = "Create" + std::string(mode);
#else
            (void)app;
            (void)core;
#endif
            check(ctx.run(method, single ? 0x3f800000 : 1) == 0x3c00, "wrong unit value");
#ifdef NOVACLR_BCL_AUDIT
            audit.app = nullptr;
            check(audit.entered == 1 && audit.returned == 1 && audit.edges.empty() &&
                  audit.helper == 1 && audit.operators == (single ? 1u : 2u) &&
                  audit.bits == 1 && audit.ctor == 1 && audit.nan && audit.abs == 1 && audit.min == 1 &&
                  audit.max == 1 && audit.service == 7, "incomplete original path");
            std::cout << "audit " << name << " operators=" << audit.operators
                      << " BitCast=" << audit.service << " ctor=" << audit.ctor << std::endl;
#endif
        }
    }
}

void rows(const Context& ctx, const char* oracle, const std::string& prefix) {
    std::ifstream stream(oracle);
    check(stream.good(), "missing oracle");
    std::vector<int32_t> inputs;
    std::array<std::vector<int32_t>, 3> values;
    int32_t x = 0;
    while (stream >> x) {
        check(inputs.empty() || inputs.back() < x, "duplicate or unordered input");
        inputs.push_back(x);
        for (auto& column : values) {
            int32_t result = 0;
            check((stream >> result) && result >= 0 && result <= UINT16_MAX, "bad oracle output");
            column.push_back(result);
        }
    }
    check(stream.eof() && inputs.size() == (prefix == "Int" ? 131077u : 274444u), "oracle cardinality");
    for (size_t index = 0; index < modes.size(); ++index) {
        const auto name = prefix + std::string(modes[index]);
        const auto method = ctx.resolve(name);
        const auto& expected = values[index];
        std::vector<int32_t> output(inputs.size(), sentinel);
        for (size_t begin = 0; begin < inputs.size(); begin += 65536) {
            const auto count = static_cast<uint32_t>(std::min<size_t>(65536, inputs.size() - begin));
            const auto code = novaclr_invoke_i32_batch(ctx.id, method, inputs.data() + begin, 1, count,
                                                       output.data() + begin);
            if (code) std::cerr << name << ' ' << diagnostic() << '\n';
            check(!code, "batch invocation");
        }
        size_t differences = 0;
        for (size_t i = 0; i < inputs.size(); ++i) {
            if (output[i] == expected[i]) continue;
            if (++differences <= 6)
                std::cerr << name << " input=0x" << std::hex << static_cast<uint32_t>(inputs[i])
                          << " expected=0x" << expected[i] << " actual=0x" << output[i] << std::dec << '\n';
        }
        std::cout << name << " rows=" << inputs.size() << " differences=" << differences << std::endl;
        check(!differences, "raw Half bits mismatch");
    }
}

const auto& find_method(const Image& core, std::string_view name, uint8_t source) {
    const auto it = std::find_if(core.methods.begin(), core.methods.end(), [&](const auto& m) {
        return m.type == "System.Half" && m.name == name && m.parameter_count == 1 &&
               core.bytes.at(m.signature_offset + m.signature_size - 1) == source;
    });
    check(it != core.methods.end(), "missing Half method");
    return *it;
}

void controls(const Image& app, const Image& runtime, const Image& core) {
    constexpr int32_t one = 0x3f800000;
    {
        Context ctx(app.bytes);
        const auto method = ctx.resolve("SingleChecked");
        ctx.run(method, one, 5);
        ctx.add(runtime.bytes);
        ctx.run(method, one, 5);
        ctx.add(core.bytes);
        check(ctx.run(method, one) == 0x3c00, "same-handle retry");
    }
    const auto probe = [&](const Bytes& image, int32_t status) {
        Context ctx(app.bytes);
        ctx.add(runtime.bytes);
        ctx.add(image);
        return ctx.run(ctx.resolve("SingleChecked"), -1082130432, status);
    };
    const auto& op = find_method(core, "op_Explicit", 12);
    const auto& ctor = find_method(core, ".ctor", 7);
    check(op.il_size > 11 && core.bytes.at(op.il_offset + 6) == 0x20 &&
          core.bytes.at(op.il_offset + 10) == 0x80, "expected sign mask");
    check(ctor.il_size == 8 && core.bytes.at(ctor.il_offset + 2) == 0x7d, "expected constructor write");
    Bytes changed = core.bytes;
    changed.at(op.il_offset + 10) = 0;
    check(probe(changed, 0) == 0x3c00, "original sign operation was bypassed");
    changed = core.bytes;
    changed.at(ctor.il_offset + 3) ^= 1;
    probe(changed, 5);
    changed = core.bytes;
    check(changed.at(op.il_offset + 0x25) == 0x22, "expected Single literal");
    changed.at(op.il_offset + 0x25) = 0x20;
    probe(changed, 3);
    changed = core.bytes;
    const auto wrong = std::find_if(core.methods.begin(), core.methods.end(), [](const auto& method) {
        return method.type == "System.BitConverter" && method.name == "SingleToInt32Bits";
    });
    check(wrong != core.methods.end() && changed.at(op.il_offset + 1) == 0x28, "expected BitConverter call");
    std::memcpy(changed.data() + op.il_offset + 2, &wrong->token, 4);
    probe(changed, 5);
    // A caller's named return must resolve to the owner's exact TypeDef.
    // Preserve the generic arity and signature width but point to another TypeRef.
    const PeView pe(app.bytes);
    const Tables tables(pe);
    uint32_t other = 0;
    for (uint32_t i = 1; i <= tables.count(1); ++i) {
        if (tables.string(tables.get(1, i, 1)) == "BitConverter") other = (i << 2) | 1u;
    }
    const auto member = tables.get(43, 1, 0);
    const auto blob = tables.blob(tables.get(10, member >> 1, 2));
    check((member & 1u) && tables.string(tables.get(10, member >> 1, 1)) == "CreateChecked" &&
          other && other < 128 && blob.size == 7 && app.bytes.at(blob.offset + 3) == 0x11,
          "unexpected caller signature");
    auto bad = app.bytes;
    bad.at(blob.offset + 4) = static_cast<uint8_t>(other);
    Context ctx(bad);
    ctx.add(runtime.bytes);
    ctx.add(core.bytes);
    ctx.run(ctx.resolve("SingleChecked"), one, 5);
    std::cout << "controls dependency-retry=1 changed-sign=1 rejected-field=1 rejected-type=1"
                 " rejected-bitcast=1 rejected-return=1" << std::endl;
}

// Step over the entire conversion, including managed scalar callees borrowed
// by the operator. No exception or exhausted probe may corrupt the plan.
void budget(const Image& app, const Image& runtime, const Image& core) {
    namespace typed = novaclr::vm::typed;
    const auto entry = std::find_if(app.methods.begin(), app.methods.end(), [](const auto& method) {
        return method.type == "HalfDestination" && method.name == "IntChecked";
    });
    check(entry != app.methods.end(), "missing budget root");
    typed::ModuleIndex index;
    const std::vector<const Image*> deps{&core, &app, &runtime};
    const auto plan = index.compile(app, *entry, deps);
    check(plan.linked_calls.size() == 1 && plan.linked_calls.begin()->second->conversion() &&
          plan.linked_calls.begin()->second->frame_bytes(), "missing nested scalar graph");
    const int32_t input = 1;
    unsigned ctor = 0, math = 0, ops = 0;
    uint64_t fuel = 0;
    for (; fuel < 1024; ++fuel) {
        try {
            check(typed::execute(plan, &input, 1, fuel, 32) == 0x3c00, "budget result");
            break;
        } catch (const novaclr::ir::Error& error) {
            check(error.status == 7, "expected budget fault");
            if (error.image != &core) continue;
            check(error.caller_image == &app && error.caller_token == entry->token,
                  "lost parent call site");
            const auto& method = core.methods.at((error.token & 0xffffffu) - 1);
            if (method.type == "System.Half" && method.name == ".ctor") ++ctor;
            if (method.type == "System.Half" && method.name == "op_Explicit") ++ops;
            if (method.type == "System.Math" && method.name == "Min") ++math;
        }
    }
    check(fuel == 277 && ctor == 4 && ops == 72 && math == 11, "wrong nested instruction accounting");
    uint32_t depth = 1;
    for (; depth < 32; ++depth) {
        try {
            check(typed::execute(plan, &input, 1, fuel, depth) == 0x3c00, "wrong result after depth fault");
            break;
        } catch (const novaclr::ir::Error& error) {
            check(error.status == 7, "unexpected depth fault");
        }
    }
    check(depth == 9, "wrong linked depth charge");
    std::cout << "budget=" << fuel << " depth=" << depth << " ctor=" << ctor
              << " operators=" << ops << " Math.Min=" << math << std::endl;
}
}  // namespace

int main(int argc, char** argv) try {
    check(argc == 6, "usage: half_destination app.dll runtime.dll core.dll single.tsv int.tsv");
    const auto app = load(argv[1]);
    const auto runtime = load(argv[2]);
    const auto core = load(argv[3]);
    controls(app, runtime, core);
    budget(app, runtime, core);
    Context ctx(app.bytes);
    ctx.add(runtime.bytes);
    ctx.add(core.bytes);
    path(ctx, app, core);
    rows(ctx, argv[4], "Single");
    rows(ctx, argv[5], "Int");
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
