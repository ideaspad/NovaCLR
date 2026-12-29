#include <novaclr.h>
#include "vm/typed/linked_scalar.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr::metadata;
using Bytes = std::vector<uint8_t>;
constexpr int32_t sentinel = -94882;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

Image load(const char* path) {
    std::ifstream stream(path, std::ios::binary);
    const Bytes data{std::istreambuf_iterator<char>(stream), {}};
    return parse_image(data.data(), data.size());
}

struct Session {
    uint64_t id = 0, app = 0;
    explicit Session(const Bytes& caller) {
        check(!novaclr_create(NOVACLR_ABI_V1, &id), "create");
        app = add(caller);
    }
    ~Session() { novaclr_destroy(id); }

    uint64_t add(const Bytes& data) const {
        uint64_t image = 0;
        check(!novaclr_load(id, data.data(), static_cast<uint32_t>(data.size()), &image), "load");
        return image;
    }

    uint64_t resolve(const std::string& name) const {
        uint64_t method = 0;
        check(!novaclr_resolve(id, app, "HalfConstrained", name.c_str(), "i32(i32)", &method), "resolve");
        return method;
    }

    int32_t call(uint64_t method, int32_t x, int32_t status = 0) const {
        int32_t value = sentinel;
        const auto code = novaclr_invoke_i32(id, method, &x, 1, &value);
        if (code != status) {
            char diagnostic[1024]{};
            uint32_t size = 0;
            novaclr_diagnostic(diagnostic, sizeof(diagnostic), &size);
            std::cerr << "status=" << code << " expected=" << status << " at " << x << ' ' << diagnostic << '\n';
        }
        check(code == status && (!code || value == sentinel), "wrong status or published output");
        return value;
    }
};

// The result TypeDef must still be the original CoreLib value, and the
// constrained receiver must refer to the same open slot as the interface.
void controls(const Image& caller, const Image& runtime, const Image& implementation) {
    {
        Session session(caller.bytes);
        const auto method = session.resolve("IntChecked");
        session.call(method, 1, 5);
        session.add(implementation.bytes);
        session.call(method, 1, 5);
        session.add(runtime.bytes);
        check(session.call(method, 1) == 0x3c00, "failed retry");
        session.add(runtime.bytes);
        session.call(method, 1, 5);
    }
    const auto altered = [&](const Bytes& app, const Bytes& core, int32_t status) {
        Session session(app);
        session.add(runtime.bytes);
        session.add(core);
        session.call(session.resolve("IntChecked"), 1, status);
    };
    const auto ctor = std::find_if(implementation.methods.begin(), implementation.methods.end(), [&](const auto& m) {
        return m.type == "System.Half" && m.name == ".ctor" && m.signature_size == 4 &&
               implementation.bytes.at(m.signature_offset + 3) == 7;
    });
    auto bytes = implementation.bytes;
    check(ctor != implementation.methods.end() && ctor->il_size == 8 && bytes.at(ctor->il_offset + 2) == 0x7d,
          "missing Half payload store");
    uint32_t field = 0;
    std::memcpy(&field, bytes.data() + ctor->il_offset + 3, sizeof(field));
    check(field >> 24 == 4, "wrong payload field");
    const novaclr::vm::typed::Module module(implementation);
    const auto flags = module.tables.offset(4, field & 0xffffffu, 0);
    check(bytes.at(flags) == 0x23, "expected readonly field");
    bytes[flags] &= 0xdf;
    altered(caller.bytes, bytes, 5);

    const auto prefix = [&](std::string_view name) {
        for (const auto& m : caller.methods) {
            if (m.type != "HalfConstrained" || m.name != name) continue;
            const auto at = m.il_offset + 1;
            check(m.il_size >= 12 && caller.bytes.at(at) == 0xfe && caller.bytes.at(at + 1) == 0x16,
                  "missing constrained prefix");
            return at + 2;
        }
        throw std::runtime_error("missing parent method");
    };
    auto app = caller.bytes;
    const auto left = prefix("Check"), right = prefix("Saturate");
    check(std::memcmp(app.data() + left, app.data() + right, 4), "missing independent receiver slots");
    std::memcpy(app.data() + left, app.data() + right, 4);
    altered(app, implementation.bytes, 3);
    std::cout << "controls retry=1 repeated-facade=1 mutable-field=1 wrong-self=1\n";
}

#ifdef NOVACLR_BCL_AUDIT
const Image* user = nullptr;
const Image* core = nullptr;
unsigned entries = 0, exits = 0, constructors = 0, helpers = 0;
extern "C" void priority_trace(const char*, const char*, uint32_t, uint32_t, uint32_t, uint32_t) {}
extern "C" void priority_managed(const uint8_t*, uint32_t, uint32_t, uint32_t,
                                 const uint8_t*, uint32_t, const char*, const char*) {}
extern "C" void priority_linked(const uint8_t* from, uint32_t caller, uint32_t il, uint32_t raw,
                                const uint8_t* to, uint32_t callee, const char* type, const char* name,
                                const char* event) {
    if (!user || std::string_view(type) != "System.Half") return;
    const std::string_view member(name), stage(event);
    const auto& method = core->methods.at((callee & 0xffffffu) - 1);
    check(!std::memcmp(to, core->sha256.data(), 32) && method.type == type && method.name == name,
          "wrong CoreLib target");
    if (member == ".ctor" && stage == "enter") ++constructors;
    if (member == "TryConvertFrom" && stage == "enter") ++helpers;
    if (member.substr(0, 6) != "Create") return;
    const auto& parent = user->methods.at((caller & 0xffffffu) - 1);
    const auto at = parent.il_offset + il;
    check(!std::memcmp(from, user->sha256.data(), 32) && il + 11 <= parent.il_size &&
          user->bytes.at(at) == 0xfe && user->bytes.at(at + 1) == 0x16 && user->bytes.at(at + 6) == 0x28 &&
          raw >> 24 == 43 && !std::memcmp(user->bytes.data() + at + 7, &raw, 4), "wrong constrained MethodSpec");
    const auto expected = parent.name == "Saturate" ? "CreateSaturating" :
                          parent.name == "Truncate" ? "CreateTruncating" : "CreateChecked";
    check(member == expected, "wrong generic conversion mode");
    if (stage == "enter") ++entries;
    if (stage == "return") ++exits;
}
#endif
}  // namespace

int main(int argc, char** argv) try {
    check(argc == 5, "usage: half_constrained caller.dll runtime.dll core.dll oracle.tsv");
    const auto caller = load(argv[1]), runtime = load(argv[2]), implementation = load(argv[3]);
    controls(caller, runtime, implementation);
    Session session(caller.bytes);
    session.add(runtime.bytes);
    session.add(implementation.bytes);
#ifdef NOVACLR_BCL_AUDIT
    user = &caller;
    core = &implementation;
#endif
    std::ifstream data(argv[4]);
    std::string name;
    int32_t input, expected;
    std::map<std::string, uint64_t> methods;
    unsigned count = 0;
    while (data >> name >> input >> expected) {
        auto& method = methods[name];
        if (!method) {
            std::cout << "case " << name << std::endl;
            method = session.resolve(name);
        }
        check(session.call(method, input) == expected, "wrong Half result");
        ++count;
    }
    check(data.eof() && count == 150 && methods.size() == 10, "incomplete rows");
#ifdef NOVACLR_BCL_AUDIT
    user = nullptr;
    check(entries == 165 && exits == entries && helpers == entries && constructors == entries, "missing managed calls");
    std::cout << "constrained Half.Create roots=" << entries << " constructors=" << constructors << '\n';
#endif
    std::cout << "PASS Half constrained rows=" << count << '\n';
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
