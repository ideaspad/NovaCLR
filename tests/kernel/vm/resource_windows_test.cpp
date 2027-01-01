#include "vm/resource_windows.h"

#include "loader/framework_input.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/static_state.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::types;
using namespace novaclr::vm;
using loader::FrameworkInput;
using metadata::ManifestResource;
using U32 = std::uint32_t;
constexpr auto resource_name = "System.Private.CoreLib.Strings.resources";

#define CHECK(condition) do { if (!(condition)) throw __LINE__; } while (false)

struct File {
    std::vector<std::uint8_t> contents;
    explicit File(const std::filesystem::path& path) {
        std::ifstream stream(path, std::ios::binary | std::ios::ate);
        const auto size = static_cast<std::streamoff>(stream.tellg());
        CHECK(size > 0 && size <= UINT32_MAX);
        contents.resize(static_cast<std::size_t>(size));
        stream.seekg(0);
        stream.read(reinterpret_cast<char*>(contents.data()), size);
        CHECK(stream.good());
    }
    Bytes bytes() const { return {contents.data(), static_cast<U32>(contents.size())}; }
};

template<class Action>
void reject(Error expected, Action action) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code != expected) {
            throw;
        }
        return;
    }
    throw __LINE__;
}

TypeId stream_type(InstantiationTable& types, TypeId assembly) {
    const auto outer = types.type(assembly).definition;
    const auto& scope = types.scope();
    const auto& tables = scope.image(outer.image).tables();
    for (U32 i = 1; i <= tables.rows(2); ++i) {
        const U32 token = 0x02000000 | i;
        if (tables.string(tables.column(token, 1)) == "ManifestResourceStream" &&
            scope.enclosing({outer.image, token}) == outer.token) {
            return types.bind_type_in(assembly, token);
        }
    }
    throw __LINE__;
}

FieldId find_field(InstantiationTable& types, TypeId type, U32 token) {
    for (const auto id : types.instance_fields(type)) {
        if (types.field(id).definition.token == token) {
            return id;
        }
    }
    throw __LINE__;
}

void run(const std::filesystem::path& fx) {
    const auto path = fx / "System.Private.CoreLib.dll";
    const FrameworkInput core(File(path).bytes(), "win-x64");
    const FrameworkInput runtime(File(fx / "System.Runtime.dll").bytes(), "win-x64");
    const BindingScope scope({&core.image(), &runtime.image()}, {&core, &runtime});
    InstantiationTable types(scope);
    LayoutTable layouts(types);
    ManagedHeap heap(types, layouts);
    auto& windows = heap.resources();
    const auto entry = ManifestResource::find(core.image(), resource_name).value();
    const auto full = windows.open(0, entry);
    CHECK(full.size_bytes() == 195359 && windows.read_unsigned(full, 0, 4) == 0xbeefcace);
    CHECK(windows.read_unsigned(full.advance(1), 0, 2) == 0xefca);
    const auto segment = full.slice(1, 8);
    CHECK(segment.advance(8).advance(-8).size_bytes() == 8);
    reject(Error::BadArgument, [&] { segment.advance(-1); });
    reject(Error::BadArgument, [&] { segment.advance(INT64_MIN); });
    reject(Error::BadArgument, [&] { segment.slice(UINT64_MAX, 1); });
    reject(Error::BadArgument, [&] { windows.read_unsigned(segment, 8, 1); });
    reject(Error::BadArgument, [&] { windows.read_unsigned(segment, 1, 8); });
    reject(Error::BadArgument, [&] { windows.read_unsigned(segment, 0, 3); });
    reject(Error::StaleHandle, [&] { windows.open(1, entry); });
    reject(Error::BadArgument, [&] { windows.open(99, entry); });
    {
        const FrameworkInput second(File(path).bytes(), "win-x64");
        const auto foreign = ManifestResource::find(second.image(), resource_name).value();
        reject(Error::StaleHandle, [&] { windows.open(0, foreign); });
    }
    // Even the identical directory and instance table do not confer rights
    // to use a capability issued by an earlier or neighboring heap.
    std::optional<ResourceWindow> expired;
    {
        ManagedHeap other(types, layouts);
        expired = other.resources().open(0, entry);
        reject(Error::StaleHandle, [&] { windows.read_unsigned(*expired, 0, 4); });
        reject(Error::StaleHandle, [&] { other.resources().read_unsigned(full, 0, 4); });
    }
    CHECK(expired->expired());
    reject(Error::StaleHandle, [&] { expired->slice(0, 0); });

    const auto module = types.module_type(0);
    const auto reader_type = types.bind_type_in(module,
        scope.find_type(0, "System.Resources", "ResourceReader").token);
    const auto manifest_type = stream_type(types, types.bind_type_in(module,
        scope.find_type(0, "System.Reflection", "RuntimeAssembly").token));
    const auto mem = find_field(types, types.base_type(manifest_type), 0x04001fb8);
    const auto hashes = find_field(types, reader_type, 0x04000838);
    const auto positions = find_field(types, reader_type, 0x0400083a);
    const auto reader = heap.allocate(reader_type);
    const auto stream = heap.allocate(manifest_type);
    const auto other_reader = heap.allocate(reader_type);
    const auto output = heap.allocate(types.szarray(types.primitive(5)), 12);
    const auto refs = heap.allocate(types.szarray(types.primitive(0x1c)), 12);
    // Low-level slot negative controls only. This does not run a managed
    // constructor and cannot establish ResourceReader execution support.
    const auto assembly = layouts.field_offset(find_field(types, manifest_type, 0x040017c2));
    const auto ums = layouts.field_offset(find_field(types, reader_type, 0x0400083e));
    CHECK(!windows.load(stream, mem) && !windows.load(reader, hashes));
    reject(Error::Unsupported, [&] { windows.store(reader, hashes, segment); });
    windows.store(stream, mem, full.advance(4));
    reject(Error::StaleHandle, [&] { windows.load(stream, mem); });
    heap.heap().write_reference(stream, assembly, heap.runtime_assembly(1));
    reject(Error::StaleHandle, [&] { windows.load(stream, mem); });
    heap.heap().write_reference(stream, assembly, heap.runtime_assembly(0));
    const auto initial = *windows.load(stream, mem);
    reject(Error::BadArgument, [&] { initial.advance(-1); });
    reject(Error::StaleHandle, [&] { windows.store(reader, hashes, initial); });
    heap.heap().write_reference(reader, ums, stream);
    windows.store(reader, hashes, initial.slice(0, 4));
    const auto child = *windows.load(reader, hashes);
    reject(Error::Unsupported, [&] { windows.store(reader, positions, child); });
    reject(Error::Unsupported, [&] { windows.store(stream, mem, child); });
    CHECK(!initial.expired() && !child.expired());
    windows.clear(stream, mem);
    CHECK(initial.expired() && child.expired());
    reject(Error::StaleHandle, [&] { windows.read_unsigned(child, 0, 1); });
    reject(Error::StaleHandle, [&] { windows.load(reader, hashes); });
    // Reverse release order (matching ResourceReader::Dispose): clearing the
    // derived reader fields AFTER the backing stream was closed and unlinked
    // must succeed cleanly and leave zero tracked field slots.
    heap.heap().write_reference(reader, ums, {});
    windows.clear(reader, hashes);
    windows.clear(reader, hashes);  // Idempotent on an already cleared slot.
    CHECK(!windows.load(reader, hashes) && windows.field_count() == 0);
    heap.heap().write_reference(reader, ums, stream);
    windows.store(stream, mem, full);
    const auto replaced = *windows.load(stream, mem);
    windows.store(reader, hashes, replaced.slice(1, 8));
    windows.store(reader, positions, replaced.slice(9, 12));
    CHECK(windows.field_count() == 3);
    // Normal order: clear reader slots first, then stream slot.
    windows.clear(reader, positions);
    windows.clear(reader, hashes);
    windows.clear(stream, mem);
    CHECK(!windows.load(reader, hashes) && !windows.load(reader, positions) &&
          !windows.load(stream, mem) && windows.field_count() == 0);
    windows.store(stream, mem, full);
    const auto rebound = *windows.load(stream, mem);
    windows.store(reader, hashes, rebound.slice(1, 8));
    const auto dependent = *windows.load(reader, hashes);
    heap.heap().write_reference(reader, ums, {});
    reject(Error::StaleHandle, [&] { windows.read_unsigned(dependent, 0, 1); });
    heap.heap().write_reference(reader, ums, stream);
    windows.store(stream, mem, full);
    CHECK(rebound.expired() && dependent.expired());
    reject(Error::StaleHandle, [&] { windows.load(reader, hashes); });
    const auto active = *windows.load(stream, mem);
    windows.store(reader, hashes, active.slice(1, 8));
    windows.store(reader, positions, active.slice(9, 12));
    const auto index = *windows.load(reader, hashes);
    CHECK(windows.field_count() == 3);
    CHECK(windows.load(reader, hashes)->size_bytes() == 8);
    CHECK(windows.load(reader, positions)->size_bytes() == 12);
    reject(Error::Unsupported, [&] { windows.store(reader, mem, full); });
    reject(Error::Unsupported, [&] { windows.store(stream, positions, full); });
    reject(Error::StaleHandle, [&] { windows.store(stream, mem, *expired); });
    reject(Error::Unsupported, [&] { windows.copy_to(full, 0, refs, 0, 8); });
    reject(Error::BadArgument, [&] { windows.copy_to(segment, 1, output, 0, 8); });
    reject(Error::BadArgument, [&] { windows.copy_to(full, 0, output, 8, 5); });
    windows.copy_to(full, full.size_bytes(), output, 12, 0);
    const auto bytes = ManagedAccess::elements(heap.heap(), output, 0, 12);
    CHECK(bytes.slice(0, 8).load_bits() == 0 && bytes.slice(8, 4).load_bits() == 0);
    windows.copy_to(*windows.load(stream, mem), 0, output, 1, 4);
    CHECK(bytes.slice(1, 4).load_bits() == 0xbeefcace);

    // A copied field word cannot mint a resource capability.
    const auto offset = layouts.resource_offset(hashes);
    heap.heap().write_bytes(other_reader, offset, heap.heap().data(reader).data + offset, sizeof(std::uintptr_t));
    reject(Error::StaleHandle, [&] { windows.load(other_reader, hashes); });
    windows.clear(other_reader, hashes);
    CHECK(!windows.load(other_reader, hashes));
    windows.clear(reader, positions);
    CHECK(!windows.load(reader, positions) && windows.field_count() == 2);

    CallStack stack(3, 16);
    stack.enter({1, 0x06000001, 4, 0}, nullptr, 0);
    ManagedValues values(stack, heap.heap());
    values.push();
    StaticState statics;
    values.set_reference(0, reader);
    values.set_reference(1, stream);
    values.set_bits(2, 1);
    const auto previous = values.local(2, layouts.storage(types.primitive(8)));
    reject(Error::Unsupported, [&] { values.resource(2); });
    values.set_resource(2, segment);
    CHECK(values.is_resource(2) && !values.is_null(2));
    reject(Error::StaleHandle, [&] { previous.store_bits(3); });
    reject(Error::Unsupported, [&] { values.load_bits(2); });
    reject(Error::Unsupported, [&] { values.reference(2); });
    reject(Error::Unsupported, [&] { values.address(2); });
    reject(Error::Unsupported, [&] { values.local(2, layouts.storage(types.primitive(8))); });
    reject(Error::StaleHandle, [&] { values.set_resource(2, *expired); });
    values.copy(3, 2);
    stack.top().il_offset = 17;
    CHECK(!values.call_chain(1, 17, 2, 21));
    stack.call({2, 0x06000002, 3, 1}, 3, 1, 3);
    stack.top().il_offset = 21;
    CHECK(!values.call_chain(1, 17, 2, 21));
    values.enter(3, 1);
    CHECK(values.call_chain(1, 17, 2, 21));
    CHECK(!values.call_chain(1, 17, 2, 20) && !values.call_chain(1, 16, 2, 21));
    CHECK(!values.call_chain(3, 17, 2, 21) && !values.call_chain(1, 17, 3, 21));
    values.clear_at(0, 2);
    values.clear_at(0, 3);
    CHECK(heap.collect(statics, values).roots == 4);
    CHECK(windows.read_unsigned(values.resource(0), 0, 2) == 0xefca);
    values.set_resource(1, values.resource(0).slice(1, 3));
    stack.ret(1, values, false);
    CHECK(!values.is_resource(2) && values.is_resource(3) && values.resource(3).size_bytes() == 3);
    CHECK(windows.read_unsigned(values.resource(3), 0, 1) == 0xef);
    CHECK(heap.collect(statics, values).objects_marked == 4 && windows.field_count() == 2);
    CHECK(windows.read_unsigned(*windows.load(reader, hashes), 0, 2) == 0xefca);
    values.clear(1);
    CHECK(heap.collect(statics, values).objects_freed == 0 && windows.field_count() == 2);
    CHECK(windows.read_unsigned(*windows.load(reader, hashes), 0, 2) == 0xefca);
    // Only the active field window now keeps the reader -> stream graph
    // alive. A C++ copy of a window alone cannot root the same objects.
    values.set_resource(0, index);
    CHECK(heap.collect(statics, values).objects_freed == 0 && windows.field_count() == 2);
    CHECK(windows.read_unsigned(values.resource(0), 0, 2) == 0xefca);
    stack.call({3, 0x06000003, 3, 1}, 0, 0, 0);
    values.enter(0, 1);
    values.clear_at(0, 0);
    CHECK(heap.collect(statics, values).objects_freed == 0 && windows.field_count() == 2);
    CHECK(windows.read_unsigned(values.resource(0), 0, 2) == 0xefca);
    stack.ret(0, values, false);
    stack.call({4, 0x06000004, 4, 0}, 0, 0, no_slot);
    values.filter(0, 1);
    CHECK(heap.collect(statics, values).objects_freed == 0 && windows.field_count() == 2);
    CHECK(windows.read_unsigned(values.resource(0), 0, 2) == 0xefca);
    values.finish_filter(0, 1);
    stack.discard();
    CHECK(heap.collect(statics, values).objects_freed == 0 && windows.field_count() == 2);

    // Keeping an owner alive never authorizes an obsolete relationship.
    heap.heap().write_reference(reader, ums, {});
    reject(Error::StaleHandle, [&] { values.resource(0); });
    reject(Error::StaleHandle, [&] { values.copy(2, 0); });
    CHECK(!values.is_resource(2));
    values.set_reference(0, reader);
    CHECK(heap.collect(statics, values).objects_freed == 1 && windows.field_count() == 1);
    CHECK(active.expired() && index.expired());
    reject(Error::StaleHandle, [&] { windows.load(stream, mem); });
    reject(Error::StaleHandle, [&] { values.set_resource(2, index); });
    reject(Error::StaleHandle, [&] { windows.load(reader, hashes); });
    values.clear(0);
    CHECK(heap.collect(statics, values).objects_freed == 1 && !windows.field_count());
    CHECK(windows.read_unsigned(full, 0, 4) == 0xbeefcace);
    windows.revoke();
    CHECK(full.expired() && segment.expired());
    reject(Error::StaleHandle, [&] { values.resource(3); });
    reject(Error::StaleHandle, [&] { values.copy(2, 3); });
    CHECK(!values.is_resource(2));
    reject(Error::StaleHandle, [&] { windows.open(0, entry); });
    reject(Error::StaleHandle, [&] { windows.read_unsigned(full, 0, 1); });
}

std::vector<std::uint8_t> build_user_resource_pe() {
    std::vector<std::uint8_t> strings{0};
    auto add_str = [&](std::string_view s) -> std::uint16_t {
        if (s.empty()) return 0;
        const auto pos = static_cast<std::uint16_t>(strings.size());
        strings.insert(strings.end(), s.begin(), s.end());
        strings.push_back(0);
        return pos;
    };
    auto put16 = [](std::vector<std::uint8_t>& out, std::uint16_t v) {
        out.push_back(static_cast<std::uint8_t>(v & 0xffu));
        out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xffu));
    };
    auto put32 = [](std::vector<std::uint8_t>& out, U32 v) {
        for (U32 i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>((v >> (8 * i)) & 0xffu));
    };
    auto put64 = [](std::vector<std::uint8_t>& out, std::uint64_t v) {
        for (U32 i = 0; i < 8; ++i) out.push_back(static_cast<std::uint8_t>((v >> (8 * i)) & 0xffu));
    };

    const auto s_mod = add_str("UserRes.dll");
    const auto s_asm = add_str("UserRes");
    const auto s_module_type = add_str("<Module>");
    const auto s_core = add_str("System.Private.CoreLib");
    const auto s_alpha = add_str("User.Alpha");
    const auto s_zero = add_str("User.Zero");

    std::vector<std::uint8_t> res_dir;
    put32(res_dir, 32u);
    for (U32 i = 0; i < 32u; ++i) {
        res_dir.push_back(static_cast<std::uint8_t>(0x10u + i));
    }
    const auto zero_off = static_cast<U32>(res_dir.size());
    put32(res_dir, 0u);

    std::vector<std::uint8_t> blobs{0, 8, 0x7c, 0xec, 0x85, 0xd7, 0xbe, 0xa7, 0x79, 0x8e};
    std::vector<std::uint8_t> md(28, 0);
    auto patch32 = [&](U32 pos, U32 v) {
        for (U32 i = 0; i < 4; ++i) md[pos + i] = static_cast<std::uint8_t>((v >> (8 * i)) & 0xffu);
    };
    auto align4 = [&] { while (md.size() % 4u != 0u) md.push_back(0); };
    patch32(0, 0x424a5342u);
    md[4] = 1;
    md[6] = 1;
    patch32(12, 8);
    md[16] = 'v'; md[17] = '4'; md[18] = '.'; md[19] = '0';
    md[26] = 5;

    auto add_hdr = [&](const char* name) {
        const auto pos = static_cast<U32>(md.size());
        md.resize(pos + 8, 0);
        while (*name) md.push_back(static_cast<std::uint8_t>(*name++));
        md.push_back(0);
        align4();
        return pos;
    };
    const auto h_til = add_hdr("#~");
    const auto h_str = add_hdr("#Strings");
    const auto h_blb = add_hdr("#Blob");
    const auto h_gid = add_hdr("#GUID");
    const auto h_us = add_hdr("#US");
    auto close_stream = [&](U32 hdr, U32 start) {
        align4();
        patch32(hdr, start);
        patch32(hdr + 4, static_cast<U32>(md.size()) - start);
    };

    const auto til_start = static_cast<U32>(md.size());
    put32(md, 0);
    put32(md, 0x01000002u);
    constexpr std::uint64_t valid = (std::uint64_t{1} << 0) | (std::uint64_t{1} << 2) |
                                    (std::uint64_t{1} << 32) | (std::uint64_t{1} << 35) |
                                    (std::uint64_t{1} << 40);
    put64(md, valid);
    put64(md, 0);
    put32(md, 1); put32(md, 1); put32(md, 1); put32(md, 1); put32(md, 2);

    put16(md, 0); put16(md, s_mod); put16(md, 1); put16(md, 0); put16(md, 0);
    put32(md, 0); put16(md, s_module_type); put16(md, 0); put16(md, 0); put16(md, 1); put16(md, 1);
    put32(md, 0x8004u);
    put16(md, 1); put16(md, 0); put16(md, 0); put16(md, 0);
    put32(md, 0); put16(md, 0); put16(md, s_asm); put16(md, 0);
    put16(md, 10); put16(md, 0); put16(md, 0); put16(md, 0);
    put32(md, 0); put16(md, 1); put16(md, s_core); put16(md, 0); put16(md, 0);
    put32(md, 0u); put32(md, 1u); put16(md, s_alpha); put16(md, 0);
    put32(md, zero_off); put32(md, 2u); put16(md, s_zero); put16(md, 0);
    close_stream(h_til, til_start);

    const auto str_start = static_cast<U32>(md.size());
    md.insert(md.end(), strings.begin(), strings.end());
    close_stream(h_str, str_start);
    const auto blb_start = static_cast<U32>(md.size());
    md.insert(md.end(), blobs.begin(), blobs.end());
    close_stream(h_blb, blb_start);
    const auto gid_start = static_cast<U32>(md.size());
    for (U32 i = 0; i < 16; ++i) md.push_back(static_cast<std::uint8_t>(0x60u + i));
    close_stream(h_gid, gid_start);
    const auto us_start = static_cast<U32>(md.size());
    md.push_back(0);
    close_stream(h_us, us_start);

    constexpr U32 kTextRva = 0x2000u;
    constexpr U32 kMdOff = 0x80u;
    const auto res_off = (kMdOff + static_cast<U32>(md.size()) + 15u) & ~15u;
    const auto text_vsize = res_off + static_cast<U32>(res_dir.size());
    const auto text_raw = (text_vsize + 0x1ffu) & ~0x1ffu;
    const auto image_size = kTextRva + ((text_vsize + 0x1fffu) & ~0x1fffu);

    std::vector<std::uint8_t> pe(0x200u + text_raw, 0);
    auto w = [&](U32 off, U32 val, U32 width = 4) {
        for (U32 i = 0; i < width; ++i) pe[off + i] = static_cast<std::uint8_t>((val >> (8 * i)) & 0xffu);
    };
    w(0, 0x5a4du, 2); w(60, 0x80u, 4); w(0x80, 0x00004550u, 4);
    w(0x84, 0x014cu, 2); w(0x86, 1u, 2); w(0x94, 0xe0u, 2); w(0x96, 0x2022u, 2);
    w(0x98, 0x010bu, 2); w(0x9a, 0x30u, 1); w(0x9c, text_raw, 4); w(0xac, kTextRva, 4);
    w(0xb4, 0x10000000u, 4); w(0xb8, 0x2000u, 4); w(0xbc, 0x0200u, 4);
    w(0xc0, 4u, 2); w(0xc8, 4u, 2); w(0xd0, image_size, 4); w(0xd4, 0x200u, 4);
    w(0xdc, 3u, 2); w(0xde, 0x8540u, 2); w(0xe0, 0x100000u, 4); w(0xe4, 0x1000u, 4);
    w(0xe8, 0x100000u, 4); w(0xec, 0x1000u, 4); w(0xf4, 16u, 4);
    w(0x168, kTextRva, 4); w(0x16c, 0x48u, 4);
    std::memcpy(pe.data() + 0x178, ".text\0\0\0", 8);
    w(0x180, text_vsize, 4); w(0x184, kTextRva, 4); w(0x188, text_raw, 4);
    w(0x18c, 0x200u, 4); w(0x19c, 0x60000020u, 4);
    w(0x200, 0x48u, 4); w(0x204, 2u, 2); w(0x206, 5u, 2);
    w(0x208, kTextRva + kMdOff, 4); w(0x20c, static_cast<U32>(md.size()), 4); w(0x210, 1u, 4);
    w(0x218, kTextRva + res_off, 4); w(0x21c, static_cast<U32>(res_dir.size()), 4);
    std::memcpy(pe.data() + 0x200u + kMdOff, md.data(), md.size());
    std::memcpy(pe.data() + 0x200u + res_off, res_dir.data(), res_dir.size());
    return pe;
}

void run_multi_image_and_copy_to_address(const std::filesystem::path& fx) {
    const auto user_pe = build_user_resource_pe();
    const metadata::CliImage user_img({user_pe.data(), static_cast<U32>(user_pe.size())});
    const FrameworkInput core(File(fx / "System.Private.CoreLib.dll").bytes(), "win-x64",
                              loader::FrameworkRole::CoreLib);
    const FrameworkInput runtime(File(fx / "System.Runtime.dll").bytes(), "win-x64",
                                 loader::FrameworkRole::Runtime);
    const FrameworkInput collections(File(fx / "System.Collections.dll").bytes(), "win-x64",
                                     loader::FrameworkRole::Collections);
    // Image 0: user assembly, 1: CoreLib, 2: System.Runtime (0 resources), 3: System.Collections
    const BindingScope scope({&user_img, &core.image(), &runtime.image(), &collections.image()},
                             {&core, &runtime, &collections});
    InstantiationTable types(scope);
    LayoutTable layouts(types);
    ManagedHeap heap(types, layouts);
    auto& windows = heap.resources();

    const auto user_alpha = ManifestResource::find(user_img, "User.Alpha").value();
    const auto user_zero = ManifestResource::find(user_img, "User.Zero").value();
    const auto core_res = ManifestResource::find(core.image(), resource_name).value();
    const auto col_res = ManifestResource::find(
        collections.image(), "FxResources.System.Collections.SR.resources").value();
    CHECK(ManifestResource::list_names(runtime.image()).empty());

    // Open across user, CoreLib, and facade framework images; reject cross-image & OOB opens.
    const auto w_user = windows.open(0, user_alpha);
    const auto w_zero = windows.open(0, user_zero);
    const auto w_core = windows.open(1, core_res);
    const auto w_col = windows.open(3, col_res);
    CHECK(w_user.size_bytes() == 32 && w_zero.size_bytes() == 0 &&
          w_core.size_bytes() == 195359 && w_col.size_bytes() == 4645);
    CHECK(windows.read_unsigned(w_user, 0, 4) == 0x13121110u &&
          windows.read_unsigned(w_col, 0, 4) == 0xbeefcaceu);
    reject(Error::StaleHandle, [&] { (void)windows.open(1, user_alpha); });
    reject(Error::StaleHandle, [&] { (void)windows.open(0, core_res); });
    reject(Error::StaleHandle, [&] { (void)windows.open(2, col_res); });
    reject(Error::BadArgument, [&] { (void)windows.open(4, user_alpha); });

    // ManifestResourceStream::_manifestAssembly provenance on user image (index 0).
    const auto core_mod = types.module_type(1);
    const auto manifest_type = stream_type(types, types.bind_type_in(core_mod,
        scope.find_type(1, "System.Reflection", "RuntimeAssembly").token));
    const auto mem = find_field(types, types.base_type(manifest_type), 0x04001fb8);
    const auto assembly_off = layouts.field_offset(find_field(types, manifest_type, 0x040017c2));
    const auto stream = heap.allocate(manifest_type);
    windows.store(stream, mem, w_user);
    reject(Error::StaleHandle, [&] { (void)windows.load(stream, mem); });
    heap.heap().write_reference(stream, assembly_off, heap.runtime_assembly(1));
    reject(Error::StaleHandle, [&] { (void)windows.load(stream, mem); });
    heap.heap().write_reference(stream, assembly_off, heap.runtime_assembly(3));
    reject(Error::StaleHandle, [&] { (void)windows.load(stream, mem); });
    heap.heap().write_reference(stream, assembly_off, heap.runtime_assembly(0));
    const auto bound_user = *windows.load(stream, mem);
    CHECK(bound_user.size_bytes() == 32 && windows.read_unsigned(bound_user, 28, 4) == 0x2f2e2d2cu);

    // copy_to_address positive tests: heap byte[] (aligned & unaligned, all width branches) + stack localloc.
    CallStack stack(2, 16);
    stack.enter({1, 0x06000001, 8, 0}, nullptr, 0);
    ManagedValues values(stack, heap.heap());
    values.push();

    const auto buf_arr = heap.allocate(types.szarray(types.primitive(5)), 48);
    const auto fill_sentinel = [&](const ManagedAddress& addr, U32 len) {
        for (U32 i = 0; i < len; ++i) {
            addr.slice(i, 1).store_bits(0xa5u);
        }
    };
    const auto buf_addr = values.view(ManagedAccess::elements(heap.heap(), buf_arr, 0, 48));
    for (U32 len : {0u, 1u, 2u, 3u, 4u, 5u, 7u, 8u, 9u, 13u, 16u, 31u, 32u}) {
        fill_sentinel(buf_addr, 48);
        const U32 dst_off = (len % 3u) + 1u;
        const U32 src_off = 32u - len;
        windows.copy_to_address(bound_user, src_off, buf_addr.slice(dst_off, 48u - dst_off), len);
        for (U32 i = 0; i < dst_off; ++i) {
            CHECK(buf_addr.slice(i, 1).load_bits() == 0xa5u);
        }
        for (U32 i = 0; i < len; ++i) {
            CHECK(buf_addr.slice(dst_off + i, 1).load_bits() == static_cast<std::uint64_t>(0x10u + src_off + i));
        }
        for (U32 i = dst_off + len; i < 48u; ++i) {
            CHECK(buf_addr.slice(i, 1).load_bits() == 0xa5u);
        }
    }
    // Zero-length copy at exact end-of-window and on 0-byte resource.
    windows.copy_to_address(bound_user, 32u, buf_addr.slice(0, 0), 0u);
    windows.copy_to_address(w_zero, 0u, buf_addr.slice(0, 0), 0u);

    // Stack localloc destination.
    const auto stack_buf = values.allocate_local(48u, 256u);
    fill_sentinel(stack_buf, 48u);
    windows.copy_to_address(bound_user, 3u, stack_buf.slice(5u, 40u), 29u);
    for (U32 i = 0; i < 5u; ++i) CHECK(stack_buf.slice(i, 1).load_bits() == 0xa5u);
    for (U32 i = 0; i < 29u; ++i) CHECK(stack_buf.slice(5u + i, 1).load_bits() == static_cast<std::uint64_t>(0x13u + i));
    for (U32 i = 34u; i < 48u; ++i) CHECK(stack_buf.slice(i, 1).load_bits() == 0xa5u);

    // Negative controls on copy_to_address (zero bytes mutated on any failure!).
    fill_sentinel(buf_addr, 48u);
    // Source OOB & integer overflow.
    reject(Error::BadArgument, [&] { windows.copy_to_address(bound_user, 32u, buf_addr, 1u); });
    reject(Error::BadArgument, [&] { windows.copy_to_address(bound_user, 33u, buf_addr, 0u); });
    reject(Error::BadArgument, [&] { windows.copy_to_address(bound_user, UINT32_MAX, buf_addr, 1u); });
    reject(Error::BadArgument, [&] { windows.copy_to_address(bound_user, 1u, buf_addr, UINT32_MAX); });
    reject(Error::BadArgument, [&] { windows.copy_to_address(bound_user, 20u, buf_addr, 13u); });
    // Destination OOB.
    reject(Error::BadArgument, [&] { windows.copy_to_address(bound_user, 0u, buf_addr.slice(0, 4u), 5u); });
    // Exceeds ManagedAccess::max_batch_bytes (16384 B).
    const auto big_arr = heap.allocate(types.szarray(types.primitive(5)), ManagedAccess::max_batch_bytes + 16u);
    const auto big_addr = values.view(ManagedAccess::elements(heap.heap(), big_arr, 0,
                                                              ManagedAccess::max_batch_bytes + 16u));
    reject(Error::LimitExceeded, [&] {
        windows.copy_to_address(w_core, 0u, big_addr, ManagedAccess::max_batch_bytes + 1u);
    });
    // Read-only destination (both non-empty and zero-length).
    reject(Error::Unsupported, [&] { windows.copy_to_address(bound_user, 0u, buf_addr.read_only(), 4u); });
    reject(Error::Unsupported, [&] { windows.copy_to_address(bound_user, 0u, buf_addr.read_only(), 0u); });
    // Null destination.
    reject(Error::Unsupported, [&] { windows.copy_to_address(bound_user, 0u, values.null_address(), 0u); });
    reject(Error::Unsupported, [&] { windows.copy_to_address(bound_user, 0u, values.null_address(), 1u); });
    // Reference-containing destination (object[]).
    const auto refs_arr = heap.allocate(types.szarray(types.primitive(0x1c)), 4);
    const auto refs_addr = values.view(ManagedAccess::elements(heap.heap(), refs_arr, 0, 4));
    reject(Error::Unsupported, [&] { windows.copy_to_address(bound_user, 0u, refs_addr, 8u); });
    reject(Error::Unsupported, [&] { windows.copy_to_address(bound_user, 0u, refs_addr, 1u); });
    reject(Error::Unsupported, [&] { windows.copy_to_address(bound_user, 0u, refs_addr, 0u); });
    // Function-pointer-containing destination (0x1b).
    const LayoutTarget host_target{static_cast<U32>(sizeof(std::uintptr_t)), 8u};
    const auto fn_elem = ManagedLayout::function_pointer(host_target);
    const auto fn_layout = ManagedLayout::aggregate(host_target, {&fn_elem});
    values.set_value(0, fn_layout);
    const auto fn_addr = values.local(0, fn_layout);
    reject(Error::Unsupported, [&] { windows.copy_to_address(bound_user, 0u, fn_addr, fn_layout.size_bytes()); });
    reject(Error::Unsupported, [&] { windows.copy_to_address(bound_user, 0u, fn_addr, 1u); });
    reject(Error::Unsupported, [&] { windows.copy_to_address(bound_user, 0u, fn_addr, 0u); });
    // Cross-heap destination: heap array, stack localloc (EXPLOIT-1A), and stack local (EXPLOIT-1B).
    {
        ManagedHeap other_heap(types, layouts);
        CallStack other_stack(2, 8);
        other_stack.enter({1, 0x06000001, 4, 0}, nullptr, 0);
        ManagedValues other_values(other_stack, other_heap.heap());
        other_values.push();
        const auto foreign_arr = other_heap.allocate(types.szarray(types.primitive(5)), 16);
        const auto foreign_addr = other_values.view(
            ManagedAccess::elements(other_heap.heap(), foreign_arr, 0, 16));
        fill_sentinel(foreign_addr, 16u);
        CHECK(!foreign_addr.belongs_to(heap.heap()) && foreign_addr.belongs_to(other_heap.heap()));
        reject(Error::StaleHandle, [&] { windows.copy_to_address(bound_user, 0u, foreign_addr, 4u); });
        reject(Error::StaleHandle, [&] { windows.copy_to_address(bound_user, 0u, foreign_addr, 0u); });
        for (U32 i = 0; i < 16u; ++i) CHECK(foreign_addr.slice(i, 1).load_bits() == 0xa5u);

        // EXPLOIT-1A: foreign stack localloc buffer (owner() == ObjectRef{0, 0}).
        const auto foreign_localloc = other_values.allocate_local(16u, 256u);
        fill_sentinel(foreign_localloc, 16u);
        CHECK(!foreign_localloc.belongs_to(heap.heap()) && foreign_localloc.belongs_to(other_heap.heap()));
        reject(Error::StaleHandle, [&] { windows.copy_to_address(w_core, 0u, foreign_localloc, 16u); });
        reject(Error::StaleHandle, [&] { windows.copy_to_address(bound_user, 0u, foreign_localloc, 0u); });
        for (U32 i = 0; i < 16u; ++i) CHECK(foreign_localloc.slice(i, 1).load_bits() == 0xa5u);

        // EXPLOIT-1B: foreign stack scalar local (owner() == ObjectRef{0, 0}).
        const auto i64_layout = ManagedLayout::primitive(host_target, StorageKind::Int64);
        other_values.set_bits(0, UINT64_C(0xa5a5a5a5a5a5a5a5));
        const auto foreign_local = other_values.local(0, i64_layout);
        CHECK(!foreign_local.belongs_to(heap.heap()) && foreign_local.belongs_to(other_heap.heap()));
        reject(Error::StaleHandle, [&] { windows.copy_to_address(w_core, 0u, foreign_local, 8u); });
        reject(Error::StaleHandle, [&] { windows.copy_to_address(bound_user, 0u, foreign_local, 0u); });
        CHECK(foreign_local.load_bits() == UINT64_C(0xa5a5a5a5a5a5a5a5));
    }
    // Verify zero bytes were mutated in buf_addr by any rejected call above.
    for (U32 i = 0; i < 48u; ++i) CHECK(buf_addr.slice(i, 1).load_bits() == 0xa5u);

    // Deterministic revocation invalidates every open and stream-bound window across all images.
    CHECK(windows.field_count() == 1);
    windows.revoke();
    windows.revoke();  // Idempotent and noexcept.
    CHECK(windows.field_count() == 0 && w_user.expired() && w_zero.expired() &&
          w_core.expired() && w_col.expired() && bound_user.expired());
    reject(Error::StaleHandle, [&] { windows.copy_to_address(w_user, 0u, buf_addr, 4u); });
    reject(Error::StaleHandle, [&] { windows.copy_to_address(bound_user, 0u, buf_addr, 0u); });
    reject(Error::StaleHandle, [&] { (void)windows.open(0, user_alpha); });
    reject(Error::StaleHandle, [&] { (void)windows.load(stream, mem); });
    reject(Error::StaleHandle, [&] { windows.store(stream, mem, w_user); });
    reject(Error::StaleHandle, [&] { windows.clear(stream, mem); });
    for (U32 i = 0; i < 48u; ++i) CHECK(buf_addr.slice(i, 1).load_bits() == 0xa5u);
}

}  // namespace

int main(int argc, char** argv) {
    try {
        CHECK(argc == 2);
        run(argv[1]);
        run_multi_image_and_copy_to_address(argv[1]);
    } catch (int line) {
        std::fprintf(stderr, "resource window assertion at line %d\n", line);
        return 1;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "resource window failure %d: %s\n", static_cast<int>(failure.code), failure.reason);
        return 1;
    } catch (const std::exception& failure) {
        std::fprintf(stderr, "%s\n", failure.what());
        return 1;
    }
    std::puts("resource windows passed: stream, reader, GC, immutable bounds and scope revocation");
    return 0;
}
