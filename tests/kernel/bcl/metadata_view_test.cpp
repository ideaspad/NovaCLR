// The plan uses real IL. Only the private VM operations are executed here.
#include "bcl/net10/managed_services.h"
#include "bcl/net10/metadata_view.h"
#include "il/decode.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/object_ops.h"

#include <cstdio>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace {
using namespace novaclr;

void require(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

std::vector<std::uint8_t> load(const char* path) {
    std::ifstream in(path, std::ios::binary);
    require(in.good(), "File missing");
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

Bytes view(const std::vector<std::uint8_t>& data) {
    require(data.size() <= UINT32_MAX, "File too large");
    return {data.data(), static_cast<std::uint32_t>(data.size())};
}

using namespace novaclr::bcl::net10;

namespace evidence = bcl::net10::detail;
using Id = std::uint32_t;

void layout_checks(const types::BindingScope& scope) {
    const auto& image = scope.image(0);
    const auto& tables = image.tables();
    const auto owner = scope.find_type(0, "System.Runtime.CompilerServices", "MethodTable").token;
    const auto fields = evidence::inspect_method_table(tables, owner);
    require(fields.component_size == 0x04001606 && fields.flags == 0x04001607 &&
            fields.base_size == 0x04001608, "Unexpected field identity");
    require(matches_array_projection(scope, {0, fields.component_size}, Service::ArrayComponentSize) &&
            matches_array_projection(scope, {0, fields.base_size}, Service::CloneBaseSize) &&
            metadata_member(scope, {0, fields.flags}) == MetadataMember::Flags, "Missing projection");
    require(!matches_array_projection(scope, {0, fields.flags}, Service::ArrayComponentSize) &&
            !matches_array_projection(scope, {0, fields.flags}, Service::CloneBaseSize) &&
            metadata_member(scope, {0, fields.base_size}) == MetadataMember::Other, "Fields interchanged");

    const auto layout = [&](Id field) {
        for (Id i = 1; i <= tables.rows(16); ++i) {
            const auto row = 0x10000000u | i;
            if (tables.column(row, 1) == (field & 0xffffff)) return row;
        }
        throw std::runtime_error("Missing layout row");
    };
    // Use detached input only. Parsing the copied tables gives no framework
    // identity. The real plan below still receives the original sealed image.
    const auto reject = [&](Id index, std::uint8_t old, std::uint8_t next) {
        const auto file = image.file();
        std::vector<std::uint8_t> copy(file.data, file.data + file.size);
        require(copy.at(index) == old && old != next, "Wrong layout control");
        copy[index] = next;
        const metadata::CliImage parsed(view(copy), metadata::PeMode::FrameworkIL);
        const auto changed = evidence::inspect_method_table(parsed.tables(), owner);
        require(!changed.flags && !changed.component_size && !changed.base_size,
                "Changed layout produced a field");
    };
    reject(tables.file_offset(layout(fields.component_size), 0), 0, 2);
    reject(tables.file_offset(layout(fields.flags), 0), 0, 4);
    reject(tables.file_offset(layout(fields.base_size), 0), 4, 0);
    reject(tables.file_offset(layout(fields.flags), 1), 7, 6);  // Duplicate at offset 0 and missing Flags.
    reject(tables.blob_file_offset(tables.column(fields.base_size, 2)) + 1, 9, 7);  // uint to ushort.
    reject(tables.file_offset(owner, 0), 0x10, 0x08);  // ExplicitLayout to SequentialLayout.
    reject(tables.file_offset(fields.flags, 0), 1, 6);  // Visibility change.
}

void consumer_checks(const types::BindingScope& scope, types::MethodId entry,
                     types::InstantiationTable& table) {
    const auto source = table.method(entry).definition;
    const auto body = scope.image(source.image).body(source.token);
    const auto original = il::decode(body.il);
    const auto inspect = [&](const std::vector<il::Decoded>& code) {
        return evidence::inspect_metadata_calls(scope, source.image, {0, 1}, code);
    };
    const auto calls = inspect(original);
    require(calls.size() == 5 && calls[0].role == MetadataMember::View &&
            calls[1].role == MetadataMember::View && calls[2].role == MetadataMember::HasEquivalence &&
            calls[3].role == MetadataMember::HasEquivalence && calls[4].role == MetadataMember::Compare,
            "Original metadata consumers missing");
    const auto producer = original.at(calls[0].instruction);
    const auto read = original.at(calls[2].instruction - 1);
    require(read.code == il::Code::Ldloc && !read.operand, "Expected first local load");
    const auto insert = [&](Id offset, std::initializer_list<std::uint8_t> extra, Id expected) {
        std::vector<std::uint8_t> copy(body.il.data, body.il.data + body.il.size);
        copy.insert(copy.begin() + offset, extra);
        const auto code = il::decode(view(copy));
        try {
            (void)inspect(code);
        } catch (const Failure& failure) {
            require(failure.code == Error::Unsupported && failure.il_offset == expected,
                    "Wrong consumer diagnosis");
            return;
        }
        throw std::runtime_error("Extra method table consumer accepted");
    };
    // Same receiver type and return type. get_ContainsGCPointers belongs to
    // CloneView, not an extra metadata consumer.
    insert(read.il_offset, {0x06, 0x28, 0x43, 0x81, 0, 6, 0x26}, read.il_offset);
    insert(read.il_offset, {0x06, 0xe0, 0x26}, read.il_offset);  // conv.u
    insert(read.il_offset, {0x12, 0, 0x26}, read.il_offset);     // ldloca.s
    insert(read.il_offset, {0x16, 0x2d, 0}, read.il_offset + 3); // extra predecessor
    insert(producer.next_offset, {0x25, 0x26}, producer.il_offset);  // dup, pop
}

void primitive_checks(const types::BindingScope& scope, types::InstantiationTable& table,
                      types::LayoutTable& layouts, vm::ManagedHeap& heap, types::MethodId unrelated) {
    // Enum.InternalGetCorElementType() instance wrapper (0x060004d0) must NOT
    // project as an entry point, and when invoked as a callee pairs MetadataView
    // with PrimitiveElement while retaining GC.KeepAlive.
    const auto method_id = table.entry({0, 0x060004d0});
    bool entry_rejected = false;
    try { (void)prepare::plan_managed(table, method_id); }
    catch (const Failure& error) { entry_rejected = error.code == Error::Unsupported; }
    require(entry_rejected, "Primitive metadata view accepted as entry point");

    Id work = 4096;
    const auto as_entry = MetadataView::prove(table, method_id, {}, true, work);
    require(!as_entry.binding(ir::ManagedOp::Call, 0x0600811bu, 1), "Entry primitive view proved");
    const auto proof = MetadataView::prove(table, method_id, {}, false, work);
    const auto view_bind = proof.binding(ir::ManagedOp::Call, 0x0600811bu, 1);
    const auto prim_bind = proof.binding(ir::ManagedOp::Call, 0x06008159u, 6);
    require(view_bind && prim_bind, "Missing Enum.InternalGetCorElementType projection");

    const ir::ValueType enum_ref{ir::Kind::Ref, table.method(method_id).owner};
    const ir::ValueType obj_ref{ir::Kind::Ref, table.primitive(0x1c)};
    ir::ManagedSite view_site{};
    view_site.op = ir::ManagedOp::Call;
    view_site.il_offset = 1u;
    view_site.source = 1u;
    view_site.destination = 1u;
    view_site.count = 1u;
    view_site.result = view_bind->value;
    view_site.binding = *view_bind;
    view_site.roots = {{0u, enum_ref}, {1u, enum_ref}};
    view_site.input_facts = {{}};
    ir::ManagedSite prim_site{};
    prim_site.op = ir::ManagedOp::Call;
    prim_site.il_offset = 6u;
    prim_site.source = 1u;
    prim_site.destination = 1u;
    prim_site.count = 1u;
    prim_site.result = prim_bind->value;
    prim_site.binding = *prim_bind;
    prim_site.roots = {{0u, enum_ref}, {1u, obj_ref}};
    prim_site.input_facts = {{}};

    vm::CallStack stack(2, 64);
    stack.enter({1, method_id, 32, 0}, nullptr, 0);
    vm::ManagedValues values(stack, heap.heap());
    values.push();
    const auto day_def = scope.find_type(0, "System", "DayOfWeek");
    const auto day_type = table.bind_type_in(table.module_type(0), day_def.token);
    const auto boxed_enum = heap.allocate(day_type);
    Id view_count = 0, prim_count = 0;
    for (const auto& site : {view_site, prim_site}) {
        const auto op = static_cast<Service>(site.binding.service);
        require(metadata_site(table, method_id, site), "Missing primitive metadata check");
        validate_restricted_site(table, method_id, site);
        const auto reject = [&](const ir::ManagedSite& altered, types::MethodId who) {
            require(!metadata_site(table, who, altered), "Altered primitive metadata site accepted");
            try {
                validate_restricted_site(table, who, altered);
            } catch (const Failure& error) {
                require(error.code == Error::Unsupported, "Unexpected primitive rejection");
                return;
            }
            throw std::runtime_error("Unrestricted primitive metadata site published");
        };
        reject(site, unrelated);
        auto copy = site;
        ++copy.il_offset;
        reject(copy, method_id);
        copy = site;
        copy.roots.clear();
        reject(copy, method_id);
        copy = site;
        copy.roots.push_back(copy.roots.back());
        reject(copy, method_id);
        copy = site;
        copy.roots.back().value = {ir::Kind::Ref, table.primitive(0x0e)};
        reject(copy, method_id);
        copy = site;
        copy.binding.writes_receiver = true;
        reject(copy, method_id);
        copy = site;
        copy.binding.writes_last_argument = true;
        reject(copy, method_id);
        copy = site;
        copy.binding.service = static_cast<Id>(
            op == Service::MetadataView ? Service::PrimitiveElement : Service::MetadataView);
        reject(copy, method_id);
        values.set_reference(site.source, boxed_enum);
        execute_service(site, values, heap, layouts);
        if (op == Service::MetadataView) {
            ++view_count;
            require(values.reference(site.destination).address == boxed_enum.address,
                    "Enum metadata view lost owner");
        } else {
            ++prim_count;
            require(values.load_bits(site.destination) == 0x08u, "Wrong enum CorElementType");
        }
    }
    require(view_count == 1 && prim_count == 1, "Missing Enum.InternalGetCorElementType sites");
}

void run(const types::BindingScope& scope) {
    types::InstantiationTable table(scope);
    // Delegate.InternalEqualTypes(object, object) in the pinned implementation.
    const auto entry = table.entry({0, 0x060004a0});
    const auto unrelated = table.entry({0, 0x06008115});
    layout_checks(scope);
    consumer_checks(scope, entry, table);
    const auto plan = prepare::plan_managed(table, entry);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    primitive_checks(scope, table, layouts, heap, unrelated);
    vm::CallStack stack(2, 128);
    stack.enter({1, entry, 64, 0}, nullptr, 0);
    vm::ManagedValues values(stack, heap.heap());
    values.push();
    const auto a = heap.allocate(table.szarray(table.primitive(8)), 3);
    const auto b = heap.allocate(table.szarray(table.primitive(8)), 5);
    const auto c = heap.allocate(table.szarray(table.primitive(5)), 3);
    std::uint32_t views = 0, flags = 0, comparisons = 0, calls = 0;
    for (const auto& method : plan.methods) {
        for (const auto& site : method.checked.sites) {
            if (site.op != ir::ManagedOp::Call) continue;
            const auto operation = static_cast<Service>(site.binding.service);
            if (operation == Service::Managed && method.id == entry &&
                metadata_member(scope, table.method(site.binding.symbol).definition) != MetadataMember::Other) {
                ++calls;
            }
            if (operation != Service::MetadataView && operation != Service::MetadataFlags &&
                operation != Service::TypeEquivalent) continue;
            require(metadata_site(table, method.id, site), "Missing declaration check");
            if (operation == Service::MetadataView) {
                // GetRawObjectDataSize has the same producer and stloc, but
                // its consumers belong exclusively to CloneView.
                auto copied = site;
                copied.il_offset = 1;
                require(!metadata_site(table, unrelated, copied), "Mismatched consumer family accepted");
                bool unsupported = false;
                try { validate_restricted_site(table, unrelated, copied); }
                catch (const Failure& failure) { unsupported = failure.code == Error::Unsupported; }
                require(unsupported, "Cross-family metadata site was published");
            }
            const auto reject = [&](const ir::ManagedSite& altered) {
                require(!metadata_site(table, method.id, altered), "Altered metadata operation");
                try {
                    validate_restricted_site(table, method.id, altered);
                } catch (const Failure& error) {
                    require(error.code == Error::Unsupported, "Unexpected rejection");
                    return;
                }
                throw std::runtime_error("Unrestricted metadata operation");
            };
            auto copy = site;
            ++copy.il_offset;
            reject(copy);
            copy = site;
            copy.binding.symbol = 0;
            reject(copy);
            copy = site;
            copy.roots.clear();
            reject(copy);
            copy = site;
            for (auto& root : copy.roots) {
                if (root.slot == copy.source) root.value.type = table.byref(table.primitive(8));
            }
            reject(copy);
            copy = site;
            for (const auto& root : site.roots) {
                if (root.slot == copy.source) copy.roots.push_back(root);
            }
            reject(copy);
            const auto def = table.method(method.id).definition;
            const auto charge = 3u * scope.image(def.image).body(def.token).il.size;
            auto work = charge;
            reserve_restricted_site(table, method.id, site, work);
            require(!work, "Missing consumer review charge");
            work = charge - 1;
            bool limited = false;
            try { reserve_restricted_site(table, method.id, site, work); }
            catch (const Failure& error) { limited = error.code == Error::LimitExceeded; }
            require(limited && work == charge - 1, "Consumer review must fail before decoding");
            copy = site;
            ++copy.source;
            reject(copy);
            copy = site;
            copy.binding.writes_receiver = true;
            reject(copy);
            copy = site;
            copy.binding.writes_last_argument = true;
            reject(copy);
            copy = site;
            copy.binding.host_callback = true;
            reject(copy);
            copy = site;
            copy.binding.parameters.front().kind = ir::Kind::NativeInt;
            reject(copy);
            const auto invoke = [&] { execute_service(site, values, heap, layouts); };
            values.set_reference(site.source, a);
            if (operation == Service::MetadataView) {
                ++views;
                invoke();
                require(values.reference(site.destination).address == a.address, "Owner lost");
                values.set_reference(site.source, {});
                bool faulted = false;
                try { invoke(); }
                catch (const vm::ObjectFault& fault) { faulted = fault.kind == vm::FaultKind::NullReference; }
                require(faulted, "Null method table source");
            } else if (operation == Service::MetadataFlags) {
                ++flags;
                invoke();
                require(!values.load_bits(site.destination), "Wrong equivalence flag");
            } else {
                ++comparisons;
                values.set_reference(site.source + 1, b);
                invoke();
                require(values.load_bits(site.destination) == 1, "Same type, distinct references");
                values.set_reference(site.source, a);
                values.set_reference(site.source + 1, c);
                invoke();
                require(!values.load_bits(site.destination), "Different array element types");
            }
        }
    }
    require(views == 2 && flags == 1 && comparisons == 1 && calls == 3, "Original managed calls missing");
}
}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 3, "Expected CoreLib and runtime facade");
        const loader::FrameworkInput core(view(load(argv[1])), "win-x64", loader::FrameworkRole::CoreLib);
        const loader::FrameworkInput runtime(view(load(argv[2])), "win-x64", loader::FrameworkRole::Runtime);
        run(types::BindingScope({&core.image(), &runtime.image()}, {&core, &runtime}));
        std::puts("Metadata view identity, rooting, operations and restricted consumers OK");
        return 0;
    } catch (const Failure& error) {
        std::fprintf(stderr, "%s token=%08x IL=%08x\n", error.reason, error.token, error.il_offset);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
