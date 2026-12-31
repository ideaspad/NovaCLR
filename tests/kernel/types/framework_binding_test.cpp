#include "loader/framework_input.h"
#include "metadata/cli_signature.h"
#include "types/binding.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <vector>

namespace {

using novaclr::Bytes;
using novaclr::Error;
using novaclr::Failure;
using novaclr::loader::FrameworkInput;
using novaclr::loader::FrameworkRole;
using novaclr::metadata::CliImage;
using novaclr::types::BindingScope;
using novaclr::types::Definition;

void check(bool ok, const char* reason) {
    if (!ok) {
        throw std::runtime_error(reason);
    }
}

template<class Action>
void reject(Error expected, Action action) {
    try {
        action();
    } catch (const Failure& error) {
        if (error.code == expected) {
            return;
        }
        throw;
    }
    throw std::runtime_error("unexpected successful binding");
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    const auto size = stream.tellg();
    check(size > 0 && size <= UINT32_MAX, "cannot read input");
    std::vector<std::uint8_t> data(static_cast<std::size_t>(size));
    stream.seekg(0);
    stream.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(size));
    check(stream.good(), "short input");
    return data;
}

Bytes bytes(const std::vector<std::uint8_t>& data) {
    return {data.data(), static_cast<std::uint32_t>(data.size())};
}

// These row numbers come from System.Reflection.Metadata on the pinned
// KernelCases and win-x64 10.0.14 assemblies, not from the runtime under test.
void verify_declarations(const BindingScope& scope, std::uint32_t cases, std::uint32_t core) {
    constexpr std::uint32_t type_rows[] = {
        0x73f, 0x79a, 0x973, 0x974, 0x797, 0xa5, 0xaca, 0xcf,
        0x98, 0x74, 0xad7, 0xac2, 0xac9, 0xa74, 0x162, 0x1ae
    };
    constexpr std::uint32_t members[] = {
        0x06008225, 0x06008317, 0x0600999e, 0x06008313, 0x04000004, 0x060005da,
        0x04000002, 0x060002bf, 0x0600a440, 0x04000002, 0x0600a3fb, 0x0600a3f9,
        0x0600a411, 0x0600a412, 0x0600a147, 0x060015a4, 0x060006ed
    };
    const auto& tables = scope.image(cases).tables();
    check(scope.core_library() == core && scope.is_framework(core) && !scope.is_framework(cases),
          "framework provenance mismatch");
    check(tables.rows(1) == std::size(type_rows) && tables.rows(10) == std::size(members),
          "unexpected KernelCases metadata");
    for (std::uint32_t i = 0; i < std::size(type_rows); ++i) {
        const auto actual = scope.type(cases, 0x01000001 + i);
        check(actual == Definition{core, 0x02000000 | type_rows[i]}, "wrong forwarded TypeDef");
        scope.validate_bases(actual);
    }
    for (std::uint32_t i = 0; i < std::size(members); ++i) {
        const auto token = 0x0a000001 + i;
        const auto parent = tables.column(token, 0);
        Definition actual{};
        if ((parent & 7u) == 4u) {
            // Resolve the nominal owner only. The instantiation table is
            // responsible for argument substitution and constraint proofs.
            const auto blob = tables.blob(tables.column(0x1b000000 | (parent >> 3), 0));
            const auto sig = novaclr::metadata::parse_signature(blob, novaclr::metadata::SignatureKind::TypeSpec);
            const auto owner = scope.type(cases, sig.return_type.token);
            actual = {owner.image, scope.find_declaration(cases, token, owner, (members[i] >> 24) == 4)};
        } else {
            actual = scope.method(cases, token);
        }
        const auto image = (members[i] >> 24) == 4 ? cases : core;
        check(actual == Definition{image, members[i]}, "wrong member declaration");
    }
}

void test_package(const std::filesystem::path& cases_path, const std::filesystem::path& directory) {
    const CliImage cases(bytes(read_file(cases_path)));
    const FrameworkInput core(bytes(read_file(directory / "System.Private.CoreLib.dll")),
                              "win-x64", FrameworkRole::CoreLib);
    const FrameworkInput runtime(bytes(read_file(directory / "System.Runtime.dll")),
                                 "win-x64", FrameworkRole::Runtime);
    const FrameworkInput collections(bytes(read_file(directory / "System.Collections.dll")),
                                     "win-x64", FrameworkRole::Collections);
    const std::vector<const FrameworkInput*> grants{&collections, &core, &runtime};
    const BindingScope scope({&cases, &runtime.image(), &collections.image(), &core.image()}, grants);
    check(scope.image_count() == 4 && !scope.framework_input(0) && scope.framework_input(3) == &core,
          "manifest lookup lost framework ownership");
    reject(Error::BadArgument, [&] { scope.framework_input(4); });
    verify_declarations(scope, 0, 3);
    verify_declarations(BindingScope({&core.image(), &runtime.image(), &cases, &collections.image()}, grants), 2, 0);
    const BindingScope ordinary({&cases, &runtime.image(), &collections.image(), &core.image()});
    check(!ordinary.core_library() && !ordinary.is_framework(3), "ungranted image became trusted");
    reject(Error::Unsupported, [&] { ordinary.method(0, 0x0a000006); });
    const BindingScope incomplete({&cases, &runtime.image(), &core.image()}, {&runtime});
    reject(Error::Unsupported, [&] { incomplete.type(0, 0x01000006); });
    reject(Error::ResolutionFailed, [&] {
        BindingScope({&cases, &runtime.image()}, {&runtime}).type(0, 0x01000006);
    });
    reject(Error::BadArgument, [&] {
        const BindingScope duplicate({&core.image()}, {&core, &core});
    });
    const CliImage copy(runtime.image().file(), novaclr::metadata::PeMode::FrameworkIL);
    reject(Error::BadArgument, [&] {
        const BindingScope substituted({&cases, &copy, &collections.image(), &core.image()}, grants);
    });
    auto data = read_file(cases_path);
    const auto& tables = cases.tables();
    const auto key = tables.column(0x23000001, 5);
    check(tables.blob(key).size == 8, "unexpected AssemblyRef public key token");
    data.at(tables.blob_file_offset(key)) ^= 1;
    const CliImage altered(bytes(data));
    reject(Error::ResolutionFailed, [&] {
        BindingScope({&altered, &core.image(), &runtime.image(), &collections.image()}, grants)
            .assembly(0, 0x23000001);
    });
    data = read_file(cases_path);
    data.at(tables.file_offset(0x23000001, 0)) ^= 1;
    const CliImage other_version(bytes(data));
    reject(Error::ResolutionFailed, [&] {
        BindingScope({&other_version, &core.image(), &runtime.image(), &collections.image()}, grants)
            .type(0, 0x01000006);
    });
    check(scope.method(0, 0x0a000006) == Definition{3, 0x060005da}, "binding after rejection changed");

    // Verify multi-level nested ExportedType resolution (System.Collections
    // forwards Dictionary`2 and its nested KeyCollection/Enumerator to CoreLib)
    // and reject cyclic or duplicate nested ExportedType metadata.
    const auto dict = scope.find_type(2, "System.Collections.Generic", "Dictionary`2");
    check(dict.image == 3 && dict == scope.find_type(3, "System.Collections.Generic", "Dictionary`2"),
          "forwarded generic collection did not land in CoreLib");
    const auto& rt_tables = runtime.image().tables();
    std::uint32_t nested_export = 0;
    std::uint32_t first_enclosing = 0;
    for (std::uint32_t row = 1; row <= rt_tables.rows(39); ++row) {
        const auto token = 0x27000000u | row;
        const auto impl = rt_tables.column(token, 4);
        if ((impl & 3u) == 2u) {
            nested_export = token;
            first_enclosing = impl >> 2;
            break;
        }
    }
    check(nested_export != 0 && first_enclosing != 0, "expected nested ExportedType in System.Runtime");
    auto rt_cycle = read_file(directory / "System.Runtime.dll");
    const auto impl_off = rt_tables.file_offset(nested_export, 4);
    const auto self_coded = ((nested_export & 0x00ffffffu) << 2) | 2u;
    const auto next_off = (nested_export & 0x00ffffffu) < rt_tables.rows(39)
        ? rt_tables.file_offset(nested_export + 1, 0) : impl_off + 2;
    const auto width = next_off - impl_off;
    check(width == 2 || width == 4, "unexpected ExportedType.Implementation width");
    for (std::uint32_t i = 0; i < width; ++i) {
        rt_cycle.at(impl_off + i) = static_cast<std::uint8_t>(self_coded >> (8 * i));
    }
    const CliImage cyclic_rt(bytes(rt_cycle), novaclr::metadata::PeMode::FrameworkIL);
    reject(Error::BadImage, [&] {
        const BindingScope bad({&cases, &cyclic_rt, &core.image()});
    });

    // Duplicate nested export under the same enclosing ExportedType must fail.
    std::uint32_t first_same_owner = 0;
    std::uint32_t second_same_owner = 0;
    std::map<std::uint32_t, std::uint32_t> nested_by_enclosing;
    for (std::uint32_t row = 1; row <= rt_tables.rows(39); ++row) {
        const auto token = 0x27000000u | row;
        const auto impl = rt_tables.column(token, 4);
        if ((impl & 3u) != 2u) {
            continue;
        }
        const auto enclosing_row = impl >> 2;
        auto [it, inserted] = nested_by_enclosing.emplace(enclosing_row, token);
        if (!inserted) {
            first_same_owner = it->second;
            second_same_owner = token;
            break;
        }
    }
    check(first_same_owner != 0 && second_same_owner != 0,
          "expected enclosing ExportedType with two nested exports in System.Runtime");
    {
        auto rt_dup = read_file(directory / "System.Runtime.dll");
        const auto src_name = rt_tables.column(first_same_owner, 2);
        const auto dst_off = rt_tables.file_offset(second_same_owner, 2);
        const auto name_w = rt_tables.file_offset(second_same_owner, 3) - dst_off;
        for (std::uint32_t i = 0; i < name_w; ++i) {
            rt_dup.at(dst_off + i) = static_cast<std::uint8_t>(src_name >> (8 * i));
        }
        const CliImage dup_rt(bytes(rt_dup), novaclr::metadata::PeMode::FrameworkIL);
        reject(Error::BadImage, [&] {
            const BindingScope bad({&cases, &dup_rt, &core.image()});
        });
    }

    // Modified base TypeSpec must be rejected by validate_bases / walk_bases.
    {
        auto mod_base = read_file(cases_path);
        const auto& ct = cases.tables();
        std::uint32_t base_spec = 0;
        for (std::uint32_t row = 1; row <= ct.rows(27); ++row) {
            const auto tok = 0x1b000000u | row;
            const auto blob = ct.blob(ct.column(tok, 0));
            if (blob.size >= 7 && blob.size < 128 && blob.data[0] == 0x15 && blob.data[1] == 0x12) {
                base_spec = tok;
                break;
            }
        }
        check(base_spec != 0, "expected generic class TypeSpec in KernelCases");
        const auto blob = ct.blob(ct.column(base_spec, 0));
        const auto blob_off = static_cast<std::size_t>(blob.data - cases.file().data);
        check(blob_off > 0 && mod_base.at(blob_off - 1) == blob.size, "unexpected TypeSpec blob length encoding");
        // Write 7-byte modified GENERICINST CLASS: CMOD_OPT(TypeDef 2) GENERICINST CLASS TypeDef 2 <I4>
        const std::uint8_t modified_base[7] = {0x20, 0x08, 0x15, 0x12, 0x08, 0x01, 0x08};
        mod_base.at(blob_off - 1) = sizeof(modified_base);
        for (std::size_t i = 0; i < sizeof(modified_base); ++i) {
            mod_base.at(blob_off + i) = modified_base[i];
        }
        const auto target_td = 0x02000002u;
        const auto ext_off = ct.file_offset(target_td, 3);
        const auto ext_w = ct.file_offset(target_td, 4) - ext_off;
        const auto coded_spec = ((base_spec & 0x00ffffffu) << 2) | 2u;
        for (std::uint32_t i = 0; i < ext_w; ++i) {
            mod_base.at(ext_off + i) = static_cast<std::uint8_t>(coded_spec >> (8 * i));
        }
        const CliImage bad_base_img(bytes(mod_base));
        const BindingScope bad_base_scope({&bad_base_img, &runtime.image(), &collections.image(), &core.image()},
                                          grants);
        reject(Error::BadImage, [&] { bad_base_scope.validate_bases({0, target_td}); });
    }

    // BindingScope::find_declaration must structurally compare TypeSpec custom
    // modifiers without throwing "TypeSpec needs an instantiation context".
    {
        auto ts_mod = read_file(cases_path);
        const auto& ct = cases.tables();
        check(ct.rows(27) >= 2, "expected at least two TypeSpec rows in KernelCases");
        std::uint32_t mref = 0;
        std::size_t mref_blob_off = 0;
        for (std::uint32_t row = 1; row <= ct.rows(10); ++row) {
            const auto tok = 0x0a000000u | row;
            const auto blob = ct.blob(ct.column(tok, 2));
            if (blob.size >= 5 && blob.size < 128) {
                mref = tok;
                mref_blob_off = static_cast<std::size_t>(blob.data - cases.file().data);
                break;
            }
        }
        std::uint32_t mdef = 0;
        std::uint32_t mdef_owner = 0;
        std::size_t mdef_blob_off = 0;
        for (std::uint32_t row = 1; row <= ct.rows(6); ++row) {
            const auto tok = 0x06000000u | row;
            const auto blob = ct.blob(ct.column(tok, 4));
            const auto off = static_cast<std::size_t>(blob.data - cases.file().data);
            if (blob.size >= 5 && blob.size < 128 && off != mref_blob_off) {
                mdef = tok;
                mdef_owner = cases.method(tok).owner;
                mdef_blob_off = off;
                break;
            }
        }
        check(mref != 0 && mdef != 0, "expected distinct MemberRef and MethodDef blobs in KernelCases");
        const auto patch_sig = [&](std::vector<std::uint8_t>& buf, std::size_t off, std::uint8_t ts_coded) {
            buf.at(off - 1) = 5;
            buf.at(off + 0) = 0x00;  // DEFAULT static
            buf.at(off + 1) = 0x00;  // 0 params
            buf.at(off + 2) = 0x20;  // CMOD_OPT
            buf.at(off + 3) = ts_coded;
            buf.at(off + 4) = 0x01;  // VOID
        };
        // Align MemberRef.Name with MethodDef.Name.
        const auto name_idx = ct.column(mdef, 3);
        const auto mref_name_off = ct.file_offset(mref, 1);
        const auto mref_name_w = ct.file_offset(mref, 2) - mref_name_off;
        for (std::uint32_t i = 0; i < mref_name_w; ++i) {
            ts_mod.at(mref_name_off + i) = static_cast<std::uint8_t>(name_idx >> (8 * i));
        }
        // Both use TypeSpec 0x1b000001 -> coded (1 << 2) | 2 = 0x06.
        patch_sig(ts_mod, mref_blob_off, 0x06);
        patch_sig(ts_mod, mdef_blob_off, 0x06);
        const CliImage matched_img(bytes(ts_mod));
        const BindingScope matched_scope({&matched_img, &runtime.image(), &collections.image(), &core.image()},
                                         grants);
        check(matched_scope.find_declaration(0, mref, {0, mdef_owner}, false) == mdef,
              "find_declaration failed to match identical TypeSpec custom modifiers");

        // Change MemberRef modifier to distinct TypeSpec 0x1b000002 -> coded (2 << 2) | 2 = 0x0a.
        patch_sig(ts_mod, mref_blob_off, 0x0a);
        const CliImage mismatched_img(bytes(ts_mod));
        const BindingScope mismatched_scope(
            {&mismatched_img, &runtime.image(), &collections.image(), &core.image()}, grants);
        reject(Error::ResolutionFailed, [&] {
            (void)mismatched_scope.find_declaration(0, mref, {0, mdef_owner}, false);
        });
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 3, "expected KernelCases.dll and win-x64 10.0.14 implementation package directory");
        test_package(argv[1], argv[2]);
        std::cout << "Framework binding: 16 TypeRef, 17 MemberRef, provenance and rejection OK\n";
        return 0;
    } catch (const Failure& error) {
        std::cerr << error.reason << " offset=" << error.file_offset << " token=" << error.token << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
    }
    return 1;
}
