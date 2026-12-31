#include "bcl/net10/resource_access.h"
#include "bcl/net10/resource_reader.h"
#include "bcl/net10/stack_span.h"
#include "il/decode.h"
#include "loader/framework_input.h"
#include "prepare/write_analysis.h"
#include "vm/assembly_borrow.h"
#include "vm/managed_heap.h"

#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;
using bcl::net10::ResourceAccess;
using Index = std::uint32_t;
using File = std::vector<std::uint8_t>;

void check(bool ok, const char* reason) {
    if (!ok) {
        throw std::runtime_error(reason);
    }
}

template<class Action>
void reject(Error expected, Action action) {
    try {
        action();
    } catch (const Failure& failure) {
        check(failure.code == expected, failure.reason);
        return;
    }
    throw std::runtime_error("resource access should have failed");
}

File read_file(const char* path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const auto size = static_cast<std::streamoff>(input.tellg());
    check(size > 0 && size <= UINT32_MAX, "file size");
    File data(static_cast<std::size_t>(size));
    input.seekg(0);
    input.read(reinterpret_cast<char*>(data.data()), size);
    check(input.good(), "input read");
    return data;
}

Bytes bytes(const File& data) {
    return {data.data(), static_cast<Index>(data.size())};
}

ResourceAccess verify_sites(types::InstantiationTable& table, types::LayoutTable& layouts) {
    using namespace bcl::net10;
    const auto reader = table.entry({1, 0x060091b3});
    const auto bytes_ctor = table.bind_method(reader, 0x0a000010);
    const auto chars_ctor = table.bind_method(reader, 0x0a000009);
    check(stack_span_allocation(table, reader, 0x36) == ir::ValueType{ir::Kind::ByRef, table.primitive(5)} &&
          is_stack_span_site(table, reader, 0x36, 5) && !is_stack_span_site(table, reader, 0x36, 3) &&
          stack_span_call(table, reader, bytes_ctor, 0x3d) && !stack_span_call(table, reader, chars_ctor, 0x3d) &&
          !stack_span_call(table, reader, bytes_ctor, 0x3c), "BinaryReader span proof");
    // Walk real call sites. The first two instance calls have no output.
    // LoadObjectV2 and its leaf both write, even when no caller needs a
    // special grant for those internal links.
    prepare::detail::WriteAnalysis writes;
    Index remaining = 1000000;
    const auto query = [&](Index caller_token, Index offset, Index token, Index slot) {
        const auto caller = table.entry({1, caller_token});
        for (const auto& ins : il::decode(table.scope().image(1).body(caller_token).il)) {
            if (ins.il_offset != offset) continue;
            check(ins.code == il::Code::Call || ins.code == il::Code::Callvirt, "missing resource call");
            const auto target = table.bind_method(caller, ins.operand);
            check(table.method(target).definition == types::Definition{1, token}, "unexpected resource method");
            const auto* summary = writes.query(table, layouts, caller, target, offset, remaining);
            if (!summary || !summary->permits(slot)) return false;
            check(summary->arguments.size() == slot + 1, "resource output position");
            check(!summary->permits(0) && !summary->permits(1), "unrelated resource input");
            return table.byref(summary->arguments[slot].referent) == table.method(target).parameters.back();
        }
        throw std::runtime_error("resource call site missing");
    };
    check(!query(0x06002ce6, 0x67, 0x06002cad, 1) && !query(0x06002ce6, 0x71, 0x06002cac, 1),
          "no output on one-argument overloads");
    check(query(0x06002ce6, 0x91, 0x06002ce7, 3) && query(0x06002ce6, 0x15f, 0x06002ce7, 3),
          "both ReadValue call sites write their locator");
    check(query(0x06002ce7, 0x13, 0x06002cae, 2), "LoadObject writes its type code");
    check(query(0x06002cae, 0x33, 0x06002cb1, 2) && query(0x06002cb1, 3, 0x06002cb2, 2),
          "LoadObjectV2 relay and leaf write the type code");
    constexpr types::Definition consumer{1, 0x060085e6};
    constexpr types::Definition wrapper{1, 0x060085e4};
    constexpr types::Definition target{1, 0x06008621};
    reject(Error::Unsupported, [&] { ResourceAccess::bind(table, wrapper, 12, wrapper, 21, target); });
    reject(Error::Unsupported, [&] { ResourceAccess::bind(table, consumer, 13, wrapper, 21, target); });
    reject(Error::Unsupported, [&] { ResourceAccess::bind(table, consumer, 12, wrapper, 20, target); });
    reject(Error::Unsupported, [&] { ResourceAccess::bind(table, consumer, 12, target, 21, wrapper); });
    reject(Error::Unsupported, [&] {
        ResourceAccess::bind(table, consumer, 12, wrapper, 21, {0, target.token});
    });
    // ResourceReader index & ReadOnlySpan<byte> positive/negative controls.
    const auto get_hash = table.entry({1, 0x06002ca3});
    const auto get_pos = table.entry({1, 0x06002ca4});
    const auto read_i4 = table.entry({1, 0x06002ca1});
    const auto hash_field = table.bind_field(get_hash, 0x04000838);
    const auto pos_field = table.bind_field(get_pos, 0x0400083a);
    const auto span_ctor = table.bind_method(read_i4, 0x0a000056);
    check(resource_reader_field(table, get_hash, hash_field, 0x12) &&
          !resource_reader_field(table, get_hash, hash_field, 0x13) &&
          !resource_reader_field(table, get_hash, pos_field, 0x12) &&
          resource_reader_call(table, get_hash, read_i4, 0x1d) &&
          !resource_reader_call(table, get_hash, read_i4, 0x1e) &&
          resource_reader_field(table, get_pos, pos_field, 0x14) &&
          resource_reader_call(table, get_pos, read_i4, 0x1f) &&
          !ResourceIndex::prove(table, read_i4).has_value() &&
          resource_span_call(table, read_i4, span_ctor, 2) &&
          !resource_span_call(table, read_i4, span_ctor, 3) &&
          !resource_span_call(table, get_hash, span_ctor, 2),
          "ResourceReader index/span verification mismatch");
    return ResourceAccess::bind(table, consumer, 12, wrapper, 21, target);
}

void run(const File& core_file, const File& fixture, const File& reference) {
    const loader::FrameworkInput core(bytes(core_file), "win-x64");
    const metadata::CliImage cases(bytes(fixture));
    const types::BindingScope scope({&cases, &core.image()}, {&core});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    const auto access = verify_sites(table, layouts);
    const auto name = [&](std::u16string_view text) {
        File units;
        for (const auto unit : text) {
            units.push_back(static_cast<std::uint8_t>(unit));
            units.push_back(static_cast<std::uint8_t>(unit >> 8));
        }
        return heap.allocate_string(table.primitive(0x0e), bytes(units));
    };
    const auto key = name(u"System.Private.CoreLib.Strings.resources");
    vm::CallStack stack(2, 32);
    vm::ManagedValues values(stack, heap.heap());
    vm::Slot args[2]{};
    const auto source = table.entry({1, 0x060085e6});
    const auto target = table.bind_method(source, 0x060085e4);
    auto& caller = stack.enter({source, 0x060085e6, 11, 2}, args, 2);
    values.push();
    values.set_reference(2, heap.runtime_assembly(1));
    const vm::AssemblyBorrow assembly(heap, values, 2);
    values.set_reference(3, heap.runtime_assembly(0));
    const vm::AssemblyBorrow other(heap, values, 3);
    values.set_bits(4, 0);
    const auto out = values.local(4, layouts.storage(table.primitive(9)));
    values.set_reference(9, heap.runtime_assembly(1));
    const vm::AssemblyBorrow duplicate(heap, values, 9);
    values.set_bits(10, 0);
    const auto unrelated_out = values.local(10, layouts.storage(table.primitive(9)));
    values.set_reference(6, key);
    values.set_address(7, out);
    caller.il_offset = 12;
    auto& wrapper = stack.call({target, 0x060085e4, 8, 3}, 5, 17, 8);
    values.enter(5, 3);
    wrapper.il_offset = 21;
    const auto open = [&] { return access.open(heap, assembly, values); };
    const auto window = open();
    check(out.load_bits() == reference.size() && window.size_bytes() == reference.size(), "out length");
    auto& windows = heap.resources();
    values.set_resource(3, window);
    check(values.is_resource(3) && values.resource(3).size_bytes() == reference.size(), "window slot");
    reject(Error::Unsupported, [&] { values.load_bits(3); });
    for (Index i = 0; i < window.size_bytes(); ++i) {
        check(windows.read_unsigned(window, i, 1) == reference[i], "resource oracle mismatch");
    }
    const auto tail = window.slice(window.size_bytes() - 2, 2);
    check(windows.read_unsigned(tail, 1, 1) == reference.back(), "last byte");
    reject(Error::BadArgument, [&] { windows.read_unsigned(tail, 1, 2); });
    reject(Error::BadArgument, [&] { window.slice(UINT64_MAX, 1); });
    reject(Error::Unsupported, open);
    check(out.load_bits() == reference.size(), "length overwritten on failure");
    out.store_bits(0);
    reject(Error::Unsupported, [&] { access.open(heap, other, values); });
    // Identical values in another slot cannot replace either address
    // required by the verified caller and callee argument transport.
    reject(Error::Unsupported, [&] { access.open(heap, duplicate, values); });
    check(!out.load_bits(), "wrong assembly root published a length");
    values.set_address(2, unrelated_out);
    reject(Error::Unsupported, open);
    check(!unrelated_out.load_bits(), "wrong caller slot received a length");
    values.set_bits(7, 0);
    const auto in_wrapper = values.local(7, layouts.storage(table.primitive(9)));
    values.set_address(2, in_wrapper);
    reject(Error::Unsupported, open);
    check(!in_wrapper.load_bits(), "wrong frame received a length");
    values.set_address(2, out);
    vm::ManagedHeap foreign(table, layouts);
    reject(Error::StaleHandle, [&] { access.open(foreign, assembly, values); });
    vm::CallStack another(1, 1);
    vm::ManagedValues unrelated(another, heap.heap());
    reject(Error::StaleHandle, [&] { access.open(heap, assembly, unrelated); });
    ++caller.il_offset;
    reject(Error::Unsupported, open);
    --caller.il_offset;
    ++wrapper.il_offset;
    reject(Error::Unsupported, open);
    --wrapper.il_offset;
    values.set_address(2, out.read_only());
    reject(Error::Unsupported, open);
    check(!out.load_bits(), "readonly length slot was mutated");
    values.set_address(2, out.slice(0, 2));
    reject(Error::Unsupported, open);
    values.set_address(2, out);
    for (auto wrong : {gc::ObjectRef{}, heap.empty_string(), heap.runtime_assembly(1), name(u"absent"),
                       name(u"system.Private.CoreLib.Strings.resources"), name(u"\u4e2d"),
                       name(std::u16string_view(u"abc\0def", 7))}) {
        values.set_reference(1, wrong);
        reject(Error::Unsupported, open);
    }
    values.set_reference(1, name(u"ILLink.Descriptors.xml"));
    check(open().size_bytes() > 0, "second embedded name");
    out.store_bits(0);
    // Check the terminated private import separately from exact metadata
    // names. No code unit after a terminator is part of this native lookup.
    const std::u16string core_name = u"System.Private.CoreLib.Strings.resources";
    const auto empty_prefix = std::u16string(1, 0) + core_name;
    values.set_reference(1, name(empty_prefix));
    reject(Error::Unsupported, open);
    check(!out.load_bits(), "empty prefix published a length");
    for (auto suffix : {std::u16string(1, 0), std::u16string(u"\0tail", 5),
                        std::u16string(1, 0) + char16_t{0xd800}}) {
        const auto text = core_name + suffix;
        const auto object = name(text);
        values.set_reference(1, object);
        const auto named = open();
        check(named.size_bytes() == reference.size() && out.load_bits() == reference.size(),
              "terminated import name length");
        for (Index i = 0; i < named.size_bytes(); ++i) {
            check(windows.read_unsigned(named, i, 1) == reference[i], "terminated import contents");
        }
        check(vm::ManagedAccess::string_units(heap.heap(), object).size_bytes() == text.size() * 2,
              "private import shortened the managed string");
        out.store_bits(0);
    }
    values.set_reference(1, key);
    windows.revoke();
    reject(Error::StaleHandle, [&] { windows.read_unsigned(tail, 0, 1); });
    reject(Error::StaleHandle, open);
    check(out.load_bits() == 0, "revoked opening committed the length");
    values.discard();
    stack.discard();
    values.set_reference(2, heap.runtime_assembly(0));
    reject(Error::StaleHandle, open);
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 4, "expected CoreLib, ResourceReference.dll and core-resource.bin");
        run(read_file(argv[1]), read_file(argv[2]), read_file(argv[3]));
        std::puts("Verified manifest import, assembly root, resource slices and .NET bytes");
        return 0;
    } catch (const Failure& error) {
        std::fprintf(stderr, "%s token=%08x offset=%08x\n", error.reason, error.token, error.il_offset);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
