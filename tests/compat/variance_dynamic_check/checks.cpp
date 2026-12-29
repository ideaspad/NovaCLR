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

// Mutate GenericParam.Flags (col 1, 2 bytes) for a TypeDef's generic parameter.
std::vector<uint8_t> mutate_typedef_gparam_flags(const std::vector<uint8_t>& raw,
                                                 std::string_view full_type_name,
                                                 uint16_t param_number,
                                                 uint16_t new_flags) {
    auto bytes = raw;
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    const typed::Module mod(image);
    uint32_t type_row = 0;
    for (uint32_t row = 1; row <= mod.tables.count(2); ++row) {
        const auto name = mod.tables.string(mod.tables.get(2, row, 1));
        const auto ns = mod.tables.string(mod.tables.get(2, row, 2));
        const std::string full = ns.empty() ? std::string(name) : (std::string(ns) + "." + std::string(name));
        if (full == full_type_name) {
            type_row = row;
            break;
        }
    }
    if (!type_row) throw std::runtime_error(std::string("TypeDef not found: ") + std::string(full_type_name));
    const uint32_t owner_coded = (type_row << 1) | 0u;
    bool patched = false;
    for (uint32_t row = 1; row <= mod.tables.count(42); ++row) {
        if (mod.tables.get(42, row, 2) == owner_coded && mod.tables.get(42, row, 0) == param_number) {
            const auto off = mod.tables.offset(42, row, 1);
            bytes[off] = static_cast<uint8_t>(new_flags & 0xffu);
            bytes[off + 1] = static_cast<uint8_t>((new_flags >> 8) & 0xffu);
            patched = true;
            break;
        }
    }
    check(patched, "TypeDef GenericParam row not found");
    return bytes;
}

void verify_refusal(uint64_t ctx, uint64_t app, const char* bad_method,
                    int32_t expected_status, std::string_view expected_substr) {
    uint64_t method = 0;
    const auto res_st = novaclr_resolve(ctx, app, "VarianceCheckApp", bad_method, "i32(i32)", &method);
    if (res_st != 0) {
        const auto msg = last_diagnostic();
        if (res_st != expected_status || msg.find(expected_substr) == std::string::npos) {
            throw std::runtime_error(std::string("unexpected resolve status=") + std::to_string(res_st) +
                                     " msg=" + msg + " expected=" + std::to_string(expected_status) +
                                     " substr=" + std::string(expected_substr));
        }
        return;
    }
    int32_t arg = 7;
    int32_t out = 0;
    const auto st = novaclr_invoke_i32(ctx, method, &arg, 1, &out);
    const auto msg = last_diagnostic();
    if (st != expected_status || msg.find(expected_substr) == std::string::npos) {
        throw std::runtime_error(std::string("unexpected invoke status=") + std::to_string(st) +
                                 " msg=" + msg + " expected=" + std::to_string(expected_status) +
                                 " substr=" + std::string(expected_substr));
    }
}

void expect_dep_tamper_and_recover(const std::vector<uint8_t>& contracts_bytes,
                                   const std::vector<uint8_t>& twin_bytes,
                                   const std::vector<uint8_t>& derived_bytes,
                                   const std::vector<uint8_t>& client_bytes,
                                   const char* bad_method,
                                   int32_t expected_status,
                                   std::string_view expected_substr,
                                   const char* recover_method,
                                   int32_t expected_recover) {
    ScopedContext sc;
    load_assembly(sc.ctx, contracts_bytes);
    load_assembly(sc.ctx, twin_bytes);
    load_assembly(sc.ctx, derived_bytes);
    const auto app = load_assembly(sc.ctx, client_bytes);
    verify_refusal(sc.ctx, app, bad_method, expected_status, expected_substr);
    // Same-context recovery on unaffected clean entry immediately after tamper refusal.
    const auto recovered = invoke_clean(sc.ctx, app, "VarianceCheckApp", recover_method, 7);
    if (recovered != expected_recover) {
        throw std::runtime_error(std::string("same-context recovery mismatch on ") + recover_method);
    }
}

void expect_client_tamper_and_recover(const std::vector<uint8_t>& contracts_bytes,
                                      const std::vector<uint8_t>& twin_bytes,
                                      const std::vector<uint8_t>& derived_bytes,
                                      const std::vector<uint8_t>& clean_client,
                                      const std::vector<uint8_t>& raw_bad_client,
                                      const char* bad_method,
                                      int32_t expected_status,
                                      std::string_view expected_substr,
                                      int32_t expected_recover) {
    const auto bad_client = rename_assembly_first_char(raw_bad_client, 'W');
    ScopedContext sc;
    load_assembly(sc.ctx, contracts_bytes);
    load_assembly(sc.ctx, twin_bytes);
    load_assembly(sc.ctx, derived_bytes);
    const auto clean = load_assembly(sc.ctx, clean_client);
    uint64_t bad = 0;
    const auto load_st = novaclr_load(sc.ctx, bad_client.data(), static_cast<uint32_t>(bad_client.size()), &bad);
    if (load_st != 0) {
        const auto msg = last_diagnostic();
        if (load_st != expected_status || msg.find(expected_substr) == std::string::npos) {
            throw std::runtime_error(std::string("unexpected load status=") + std::to_string(load_st) +
                                     " msg=" + msg + " expected=" + std::to_string(expected_status) +
                                     " substr=" + std::string(expected_substr));
        }
    } else {
        verify_refusal(sc.ctx, bad, bad_method, expected_status, expected_substr);
    }
    // Same-context recovery on the clean client assembly immediately after tamper refusal.
    const auto recovered = invoke_clean(sc.ctx, clean, "VarianceCheckApp", bad_method, 7);
    if (recovered != expected_recover) {
        throw std::runtime_error(std::string("same-context recovery mismatch on ") + bad_method);
    }
}

}  // namespace

int main(int argc, char** argv) try {
    check(argc == 5,
          "usage: variance_dynamic_checks <ContractsLib.dll> <TwinContractsLib.dll> <DerivedLib.dll> <VarianceClient.dll>");
    const auto contracts_bytes = read_bytes(argv[1]);
    const auto twin_bytes = read_bytes(argv[2]);
    const auto derived_bytes = read_bytes(argv[3]);
    const auto client_bytes = read_bytes(argv[4]);

    // Capture clean baseline outputs first.
    int32_t ref_array = 0;
    int32_t ref_local = 0;
    {
        ScopedContext sc;
        load_assembly(sc.ctx, contracts_bytes);
        load_assembly(sc.ctx, twin_bytes);
        load_assembly(sc.ctx, derived_bytes);
        const auto app = load_assembly(sc.ctx, client_bytes);
        ref_array = invoke_clean(sc.ctx, app, "VarianceCheckApp", "ArrayCovarianceIsInstAndCast", 7);
        ref_local = invoke_clean(sc.ctx, app, "VarianceCheckApp", "LocalVarianceAndInvariance", 7);
    }

    // M1: ContractsLib IProducer`1 GenericParam.Flags 1 -> 3 (invalid variance bits).
    expect_dep_tamper_and_recover(
        mutate_typedef_gparam_flags(contracts_bytes, "VarContracts.IProducer`1", 0, 3),
        twin_bytes, derived_bytes, client_bytes,
        "CustomCovariantCrossAssembly", 3, "invalid GenericParam flags",
        "ArrayCovarianceIsInstAndCast", ref_array);

    // M2: ContractsLib IProducer`1 GenericParam.Flags 1 -> 2 (contravariant T in return position).
    expect_dep_tamper_and_recover(
        mutate_typedef_gparam_flags(contracts_bytes, "VarContracts.IProducer`1", 0, 2),
        twin_bytes, derived_bytes, client_bytes,
        "CustomCovariantCrossAssembly", 3, "illegal variant parameter position",
        "ArrayCovarianceIsInstAndCast", ref_array);

    // M3: ContractsLib IConsumer`1 GenericParam.Flags 2 -> 1 (covariant T in parameter position).
    expect_dep_tamper_and_recover(
        mutate_typedef_gparam_flags(contracts_bytes, "VarContracts.IConsumer`1", 0, 1),
        twin_bytes, derived_bytes, client_bytes,
        "CustomContravariantAndDiamond", 3, "illegal variant parameter position",
        "ArrayCovarianceIsInstAndCast", ref_array);

    // M4: DerivedLib IDiamondProducer`1 GenericParam.Flags 1 -> 2 (in T inheriting out T ILeftProducer<T>).
    expect_dep_tamper_and_recover(
        contracts_bytes, twin_bytes,
        mutate_typedef_gparam_flags(derived_bytes, "VarDerived.IDiamondProducer`1", 0, 2),
        client_bytes,
        "CustomCovariantCrossAssembly", 3, "illegal variant parameter position",
        "ArrayCovarianceIsInstAndCast", ref_array);

    // M5: DerivedLib IDiamondBridge`2 param 1 GenericParam.Flags 2 -> 3 (checked via pure typeof/ldtoken).
    expect_dep_tamper_and_recover(
        contracts_bytes, twin_bytes,
        mutate_typedef_gparam_flags(derived_bytes, "VarDerived.IDiamondBridge`2", 1, 3),
        client_bytes,
        "TypeAssignableCustomInterfaces", 3, "invalid GenericParam flags",
        "ArrayCovarianceIsInstAndCast", ref_array);

    // M6: VarianceClient local ILocalOut`1 GenericParam.Flags 1 -> 3.
    expect_client_tamper_and_recover(
        contracts_bytes, twin_bytes, derived_bytes, client_bytes,
        mutate_typedef_gparam_flags(client_bytes, "ILocalOut`1", 0, 3),
        "LocalVarianceAndInvariance", 3, "invalid GenericParam flags",
        ref_local);

    // M7: VarianceClient local ILocalIn`1 GenericParam.Flags 2 -> 1.
    expect_client_tamper_and_recover(
        contracts_bytes, twin_bytes, derived_bytes, client_bytes,
        mutate_typedef_gparam_flags(client_bytes, "ILocalIn`1", 0, 1),
        "LocalVarianceAndInvariance", 3, "illegal variant parameter position",
        ref_local);

    std::cout << "VarianceDynamicChecks mutations=7 recovery=1\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
