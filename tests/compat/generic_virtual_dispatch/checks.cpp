#include "metadata/image.h"
#include "novaclr.h"
#include "vm/typed/plan.h"

#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::vm;

void check(bool ok, const char* msg) {
    if (!ok) throw std::runtime_error(msg);
}

std::vector<uint8_t> read_bytes(const char* path) {
    std::ifstream in(path, std::ios::binary);
    check(in.good(), path);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

struct ScopedContext {
    uint64_t ctx = 0;
    ScopedContext() {
        check(novaclr_create(NOVACLR_ABI_V1, &ctx) == 0 && ctx != 0, "novaclr_create failed");
    }
    ~ScopedContext() {
        if (ctx) novaclr_destroy(ctx);
    }
};

uint64_t load_assembly(uint64_t ctx, const std::vector<uint8_t>& bytes) {
    uint64_t handle = 0;
    check(bytes.size() <= UINT32_MAX, "image too large");
    check(novaclr_load(ctx, bytes.data(), static_cast<uint32_t>(bytes.size()), &handle) == 0 && handle != 0,
          "novaclr_load failed");
    return handle;
}

std::string last_diagnostic() {
    uint32_t needed = 0;
    novaclr_diagnostic(nullptr, 0, &needed);
    if (!needed) return {};
    std::string buf(needed, '\0');
    novaclr_diagnostic(buf.data(), needed, &needed);
    while (!buf.empty() && buf.back() == '\0') buf.pop_back();
    return buf;
}

int32_t invoke_clean(uint64_t ctx, uint64_t assembly, const char* type_name, const char* method_name, int32_t arg) {
    uint64_t method = 0;
    if (novaclr_resolve(ctx, assembly, type_name, method_name, "i32(i32)", &method) != 0 || !method)
        throw std::runtime_error(std::string("novaclr_resolve failed on ") + method_name + ": " + last_diagnostic());
    int32_t out = 0;
    const auto st = novaclr_invoke_i32(ctx, method, &arg, 1, &out);
    if (st != 0)
        throw std::runtime_error(std::string("novaclr_invoke_i32 failed on ") + method_name +
                                 " status=" + std::to_string(st) + ": " + last_diagnostic());
    return out;
}

std::vector<uint8_t> rename_assembly_first_char(std::vector<uint8_t> bytes, char replacement) {
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    const typed::Module mod(image);
    const auto name = mod.tables.string(mod.tables.get(32, 1, 7));
    check(!name.empty(), "empty assembly name");
    const auto* base = image.bytes.data();
    const auto pos = static_cast<size_t>(reinterpret_cast<const uint8_t*>(name.data()) - base);
    check(pos < bytes.size(), "assembly name offset out of range");
    bytes[pos] = static_cast<uint8_t>(replacement);
    return bytes;
}

void expect_tamper_and_recover(const std::vector<uint8_t>& base_bytes,
                               const std::vector<uint8_t>& twin_bytes,
                               const std::vector<uint8_t>& clean_app,
                               const std::vector<uint8_t>& raw_bad_app,
                               const char* bad_method, int32_t expected_status,
                               std::string_view expected_substr,
                               int32_t expected_recover) {
    const auto bad_app = rename_assembly_first_char(raw_bad_app, 'B');
    ScopedContext sc;
    load_assembly(sc.ctx, base_bytes);
    load_assembly(sc.ctx, twin_bytes);
    const auto clean = load_assembly(sc.ctx, clean_app);
    uint64_t app = 0;
    const auto load_st = novaclr_load(sc.ctx, bad_app.data(), static_cast<uint32_t>(bad_app.size()), &app);
    if (load_st != 0) {
        const auto msg = last_diagnostic();
        if (load_st != expected_status || msg.find(expected_substr) == std::string::npos) {
            throw std::runtime_error(std::string("unexpected load status=") + std::to_string(load_st) +
                                     " msg=" + msg + " expected=" + std::to_string(expected_status) +
                                     " substr=" + std::string(expected_substr));
        }
    } else {
        uint64_t method = 0;
        const auto res_st = novaclr_resolve(sc.ctx, app, "DispatchApp", bad_method, "i32(i32)", &method);
        if (res_st != 0) {
            const auto msg = last_diagnostic();
            if (res_st != expected_status || msg.find(expected_substr) == std::string::npos) {
                throw std::runtime_error(std::string("unexpected resolve status=") + std::to_string(res_st) +
                                         " msg=" + msg + " expected=" + std::to_string(expected_status) +
                                         " substr=" + std::string(expected_substr));
            }
        } else {
            int32_t arg = 7, out = 0;
            const auto st = novaclr_invoke_i32(sc.ctx, method, &arg, 1, &out);
            const auto msg = last_diagnostic();
            if (st != expected_status || msg.find(expected_substr) == std::string::npos) {
                throw std::runtime_error(std::string("unexpected invoke status=") + std::to_string(st) +
                                         " msg=" + msg + " expected=" + std::to_string(expected_status) +
                                         " substr=" + std::string(expected_substr));
            }
        }
    }
    // Same-context recovery on the clean assembly immediately after tamper refusal.
    const auto recovered = invoke_clean(sc.ctx, clean, "DispatchApp", bad_method, 7);
    if (recovered != expected_recover) {
        throw std::runtime_error(std::string("same-context recovery mismatch on ") + bad_method);
    }
}

uint32_t find_method_token(const metadata::Image& image, std::string_view type, std::string_view name) {
    for (const auto& m : image.methods) {
        if (m.type == type && m.name == name) return m.token;
    }
    throw std::runtime_error(std::string("method not found: ") + std::string(type) + "::" + std::string(name));
}

// 1. Mutate GenericParam.Flags (col 1, 2 bytes) for a method's first generic param.
std::vector<uint8_t> mutate_method_gparam_flags(const std::vector<uint8_t>& raw,
                                                std::string_view type, std::string_view name,
                                                uint16_t new_flags) {
    auto bytes = raw;
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    const typed::Module mod(image);
    const auto token = find_method_token(image, type, name);
    const auto owner_coded = ((token & 0xffffffu) << 1) | 1u;
    bool patched = false;
    for (uint32_t row = 1; row <= mod.tables.count(42); ++row) {
        if (mod.tables.get(42, row, 2) == owner_coded && mod.tables.get(42, row, 0) == 0) {
            const auto off = mod.tables.offset(42, row, 1);
            bytes[off] = static_cast<uint8_t>(new_flags & 0xffu);
            bytes[off + 1] = static_cast<uint8_t>((new_flags >> 8) & 0xffu);
            patched = true;
            break;
        }
    }
    check(patched, "GenericParam row not found");
    return bytes;
}

// 2. Mutate MethodSpec Instantiation blob for a call inside a given caller method.
std::vector<uint8_t> mutate_method_spec_arg(const std::vector<uint8_t>& raw,
                                            std::string_view caller_type, std::string_view caller_name,
                                            std::string_view target_method_name,
                                            uint8_t from_elem, uint8_t to_elem) {
    auto bytes = raw;
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    const typed::Module mod(image);
    const auto caller_tok = find_method_token(image, caller_type, caller_name);
    const auto& caller = image.methods.at((caller_tok & 0xffffffu) - 1);
    bool patched = false;
    for (size_t i = 0; i + 5 <= caller.il_size; ++i) {
        const uint8_t op = bytes[caller.il_offset + i];
        if (op != 0x28 && op != 0x6f) continue;
        uint32_t tok = 0;
        std::memcpy(&tok, bytes.data() + caller.il_offset + i + 1, 4);
        if ((tok >> 24) != 43) continue;
        const auto coded = mod.tables.get(43, tok & 0xffffffu, 0);
        if (!(coded & 1u)) continue;
        const auto mname = mod.tables.string(mod.tables.get(10, coded >> 1, 1));
        if (mname != target_method_name) continue;
        const auto blob = mod.tables.blob(mod.tables.get(43, tok & 0xffffffu, 1));
        if (blob.size == 3 && bytes[blob.offset] == 0x0a && bytes[blob.offset + 1] == 0x01 &&
            bytes[blob.offset + 2] == from_elem) {
            bytes[blob.offset + 2] = to_elem;
            patched = true;
            break;
        }
    }
    check(patched, "MethodSpec blob not found");
    return bytes;
}

// 3. Rewrite callvirt (0x6f) to direct call (0x28) on an imported abstract generic method.
std::vector<uint8_t> mutate_callvirt_to_call(const std::vector<uint8_t>& raw,
                                             std::string_view caller_type, std::string_view caller_name,
                                             std::string_view target_method_name) {
    auto bytes = raw;
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    const typed::Module mod(image);
    const auto caller_tok = find_method_token(image, caller_type, caller_name);
    const auto& caller = image.methods.at((caller_tok & 0xffffffu) - 1);
    bool patched = false;
    for (size_t i = 0; i + 5 <= caller.il_size; ++i) {
        if (bytes[caller.il_offset + i] != 0x6f) continue;
        uint32_t tok = 0;
        std::memcpy(&tok, bytes.data() + caller.il_offset + i + 1, 4);
        if ((tok >> 24) != 43) continue;
        const auto coded = mod.tables.get(43, tok & 0xffffffu, 0);
        if (!(coded & 1u)) continue;
        const auto mname = mod.tables.string(mod.tables.get(10, coded >> 1, 1));
        if (mname != target_method_name) continue;
        bytes[caller.il_offset + i] = 0x28;
        patched = true;
        break;
    }
    check(patched, "callvirt target not found");
    return bytes;
}

// 4. Clear newslot (0x100) on a MethodDef's Flags (col 2, 2 bytes).
std::vector<uint8_t> clear_method_newslot(const std::vector<uint8_t>& raw,
                                          std::string_view type, std::string_view name) {
    auto bytes = raw;
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    const typed::Module mod(image);
    const auto token = find_method_token(image, type, name);
    const auto row = token & 0xffffffu;
    const auto off = mod.tables.offset(6, row, 2);
    uint16_t flags = static_cast<uint16_t>(bytes[off] | (uint16_t{bytes[off + 1]} << 8));
    check((flags & 0x100u) != 0, "expected newslot flag");
    flags = static_cast<uint16_t>(flags & ~0x100u);
    bytes[off] = static_cast<uint8_t>(flags & 0xffu);
    bytes[off + 1] = static_cast<uint8_t>((flags >> 8) & 0xffu);
    return bytes;
}

// 5. Point ConcreteAbstractSelector.Transform's Name index to another method's Name index so abstract slot is missing.
std::vector<uint8_t> rename_method_to_other(const std::vector<uint8_t>& raw,
                                            std::string_view type, std::string_view name,
                                            std::string_view donor_type, std::string_view donor_name) {
    auto bytes = raw;
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    const typed::Module mod(image);
    const auto row = find_method_token(image, type, name) & 0xffffffu;
    const auto donor_row = find_method_token(image, donor_type, donor_name) & 0xffffffu;
    const auto off = mod.tables.offset(6, row, 3);
    const auto donor_off = mod.tables.offset(6, donor_row, 3);
    const size_t width = mod.tables.offset(6, row, 4) - off;
    check(width == 2 || width == 4, "unexpected #Strings index width");
    std::memcpy(bytes.data() + off, bytes.data() + donor_off, width);
    return bytes;
}

}  // namespace

int main(int argc, char** argv) try {
    check(argc == 4, "usage: generic_virtual_checks <BaseLib.dll> <TwinLib.dll> <AppClient.dll>");
    const auto base_bytes = read_bytes(argv[1]);
    const auto twin_bytes = read_bytes(argv[2]);
    const auto app_bytes = read_bytes(argv[3]);

    // Capture clean reference outputs first.
    int32_t ref_override = 0, ref_iface = 0, ref_refargs = 0, ref_abs = 0, ref_sealed = 0, ref_control = 0;
    {
        ScopedContext sc;
        load_assembly(sc.ctx, base_bytes);
        load_assembly(sc.ctx, twin_bytes);
        const auto app = load_assembly(sc.ctx, app_bytes);
        ref_override = invoke_clean(sc.ctx, app, "DispatchApp", "CallerOverrideClass", 7);
        ref_iface = invoke_clean(sc.ctx, app, "DispatchApp", "CallerInterfaceDirect", 7);
        ref_refargs = invoke_clean(sc.ctx, app, "DispatchApp", "ClassConstraintRefArgs", 7);
        ref_abs = invoke_clean(sc.ctx, app, "DispatchApp", "AbstractGenericBaseConcrete", 7);
        ref_sealed = invoke_clean(sc.ctx, app, "DispatchApp", "CallerSealedAndHidden", 7);
        ref_control = invoke_clean(sc.ctx, app, "DispatchApp", "Control", 7);
    }

    // Mutation 1: Caller class generic override constraint mismatch (LocalWorker.Route<U> adds where U : class).
    expect_tamper_and_recover(base_bytes, twin_bytes, app_bytes,
                              mutate_method_gparam_flags(app_bytes, "LocalWorker", "Route", 4),
                              "CallerOverrideClass", 3, "generic class override constraint mismatch",
                              ref_override);

    // Mutation 2: Caller interface generic implementation constraint mismatch (LocalDirectFace.Route<U>).
    expect_tamper_and_recover(base_bytes, twin_bytes, app_bytes,
                              mutate_method_gparam_flags(app_bytes, "LocalDirectFace", "Route", 4),
                              "CallerInterfaceDirect", 3, "generic interface constraint mismatch",
                              ref_iface);

    // Mutation 3: Value-type argument Int32 (0x08) violates where U : class on CheckedRef<string>.
    expect_tamper_and_recover(base_bytes, twin_bytes, app_bytes,
                              mutate_method_spec_arg(app_bytes, "DispatchApp", "ClassConstraintRefArgs",
                                                     "CheckedRef", 0x0e, 0x08),
                              "ClassConstraintRefArgs", 5, "constraint",
                              ref_refargs);

    // Mutation 4: Direct call (0x28) to imported abstract generic method AbstractSelector<int>.Transform<int>.
    expect_tamper_and_recover(base_bytes, twin_bytes, app_bytes,
                              mutate_callvirt_to_call(app_bytes, "DispatchApp", "AbstractGenericBaseConcrete",
                                                      "Transform"),
                              "AbstractGenericBaseConcrete", 3, "direct imported generic abstract call",
                              ref_abs);

    // Mutation 5: Clearing newslot on LocalHidden.Route<U> attempts to override sealed override LocalSealed.Route<U>.
    expect_tamper_and_recover(base_bytes, twin_bytes, app_bytes,
                              clear_method_newslot(app_bytes, "LocalHidden", "Route"),
                              "CallerSealedAndHidden", 3, "final",
                              ref_sealed);

    // Mutation 6: Missing concrete implementation of imported abstract generic method AbstractSelector<int>.Transform.
    expect_tamper_and_recover(base_bytes, twin_bytes, app_bytes,
                              rename_method_to_other(app_bytes, "ConcreteAbstractSelector", "Transform",
                                                     "DispatchApp", "Control"),
                              "AbstractGenericBaseConcrete", 3, "missing imported virtual implementation",
                              ref_abs);

    // Mutation 7: Unsupported I8 (0x0a) MethodSpec type argument on BaseWorker.Route<int>.
    expect_tamper_and_recover(base_bytes, twin_bytes, app_bytes,
                              mutate_method_spec_arg(app_bytes, "DispatchApp", "Control", "Route", 0x08, 0x0a),
                              "Control", 5, "unsupported imported method argument",
                              ref_control);

    std::cout << "GenericVirtualChecks mutations=7 recovery=1\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
