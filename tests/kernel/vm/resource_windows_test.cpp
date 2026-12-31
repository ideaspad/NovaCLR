#include "vm/resource_windows.h"

#include "loader/framework_input.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/static_state.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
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
    reject(Error::Unsupported, [&] { windows.open(1, entry); });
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

}  // namespace

int main(int argc, char** argv) {
    try {
        CHECK(argc == 2);
        run(argv[1]);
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
