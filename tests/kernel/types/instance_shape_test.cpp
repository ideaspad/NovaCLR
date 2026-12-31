#include "loader/framework_input.h"
#include "types/layout_table.h"
#include "vm/managed_heap.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <type_traits>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::types;
using Vector = std::vector<std::uint32_t>;
static_assert(!std::is_convertible_v<InstanceShape, const ManagedLayout&>);

void require(bool ok) {
    if (!ok) {
        throw std::runtime_error("Wrong inspected shape");
    }
}

template <class Action>
void denied(Action action, Error expected = Error::Unsupported) {
    try {
        action();
    } catch (const Failure& error) {
        if (error.code == expected) {
            return;
        }
        throw;
    }
    throw std::runtime_error("Unexpected instance capability");
}

std::vector<std::uint8_t> read(const char* name) {
    std::ifstream file(name, std::ios::binary);
    return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(file), {});
}

Bytes view(const std::vector<std::uint8_t>& image) {
    require(!image.empty() && image.size() <= UINT32_MAX);
    return {image.data(), static_cast<std::uint32_t>(image.size())};
}

void exercise(const BindingScope& scope, bool ordinary_first) {
    InstantiationTable types(scope);
    LayoutTable layouts(types);
    vm::ManagedHeap heap(types, layouts);
    const auto module = types.module_type(0);
    const auto id = [&](const char* name) {
        return types.bind_type_in(module, scope.find_type(0, "Check", name).token);
    };
    const auto row = id("Row");
    const auto parent = types.base_type(row);
    const auto parent_fields = types.instance_fields(parent);
    const auto child_fields = types.instance_fields(row);
    require(parent_fields.size() == 2 && child_fields.size() == 3);
    const auto ordinary = [&] {
        denied([&] { layouts.object_data(row); });
        denied([&] { heap.allocate(row); });
        denied([&] { layouts.field_offset(parent_fields[0]); });
        denied([&] { layouts.field_offset(child_fields[0]); });
    };
    if (ordinary_first) {
        ordinary();
    }
    const auto record = layouts.instance_shape(row);
    require(!record.is_abstract() && record.requires_lifetime());
    require(record.reference_offsets() == Vector{0, 16});
    require(record.field_offsets() == Vector{24, 16, 9});
    require(layouts.instance_offset(parent_fields[1]) == 8);
    require(layouts.instance_offset(child_fields[1]) == 16);
    ordinary();
    require(&record.field_offsets() == &layouts.instance_shape(row).field_offsets());
    require(layouts.instance_shape(parent).is_abstract() && layouts.instance_shape(parent).requires_lifetime());
    require(!layouts.instance_shape(types.primitive(0x1c)).requires_lifetime());
    require(!layouts.instance_shape(id("DifferentSlot")).requires_lifetime());
    require(!layouts.instance_shape(id("NonVirtual")).requires_lifetime());
    denied([&] { layouts.instance_shape(id("Raw")); });
    denied([&] { layouts.instance_offset(types.instance_fields(id("Raw")).at(0)); });
    denied([&] { layouts.instance_shape(id("Borrowed")); });
    denied([&] { layouts.instance_shape(id("Data")); });
    denied([&] { layouts.instance_offset(types.instance_fields(id("Data")).at(0)); });
    const auto& rows = scope.image(0).tables();
    const auto token = types.type(row).definition.token;
    const auto first = rows.column(token, 4);
    const auto next = rows.column(token + 1, 4);
    const auto method = types.entry({0, 0x06000000u | rows.column(token, 5)});
    bool checked_static = false;
    for (auto i = first; i < next; ++i) {
        const auto field = types.bind_field(method, 0x04000000u | i);
        if (types.field(field).flags & 0x10) {
            denied([&] { layouts.instance_offset(field); }, Error::BadArgument);
            checked_static = true;
        }
    }
    require(checked_static);
    const auto regular = id("Regular");
    require(!layouts.instance_shape(regular).requires_lifetime());
    require(layouts.object_data(regular).field_offsets() == layouts.instance_shape(regular).field_offsets());
    require(layouts.object_data(regular).reference_offsets() == Vector{0});
    const auto fields = id("ManagedFields");
    denied([&] { layouts.object_data(fields); });
    require(layouts.instance_shape(fields).reference_offsets() == Vector{0, 8, 16});
    const auto list = types.instance_fields(fields);
    require(list.size() == 3);
    for (unsigned i = 0; i < 3; ++i) {
        require(layouts.instance_offset(list[i]) == i * 8);
        denied([&] { layouts.field_offset(list[i]); });
    }
    denied([&] { layouts.object_data(fields); });
    const auto core = scope.core_library().value();
    const auto framework = [&](const char* ns, const char* name) {
        return types.bind_type_in(types.module_type(core), scope.find_type(core, ns, name).token);
    };
    for (const auto type : {framework("Microsoft.Win32.SafeHandles", "SafeWaitHandle"),
                            framework("System.Buffers", "ArrayPoolEventSource"),
                            framework("System.Diagnostics.Tracing", "EventSource")}) {
        if (ordinary_first) denied([&] { layouts.object_data(type); });
        const auto shape = layouts.instance_shape(type);
        require(shape.requires_lifetime() && !shape.is_abstract());
        if (!ordinary_first) {
            const auto& metadata = scope.image(core).tables();
            const auto definition = types.type(type).definition.token;
            const auto name = metadata.string(metadata.column(definition, 1));
            const auto ns = metadata.string(metadata.column(definition, 2));
            const auto rounded = (shape.size_bytes() + 7u) & ~7u;
            std::printf("%.*s.%.*s raw %u\n", static_cast<int>(ns.size()), ns.data(),
                        static_cast<int>(name.size()), name.data(), rounded);
            for (auto current = type; current != types.primitive(0x1c); current = types.base_type(current)) {
                const auto parent_name = metadata.string(metadata.column(types.type(current).definition.token, 1));
                for (const auto f : types.instance_fields(current)) {
                    const auto field = metadata.string(metadata.column(types.field(f).definition.token, 1));
                    std::printf("%.*s %.*s %u\n", static_cast<int>(parent_name.size()), parent_name.data(),
                                static_cast<int>(field.size()), field.data(), layouts.instance_offset(f));
                }
            }
        }
        denied([&] { layouts.object_data(type); });
        denied([&] { heap.descriptor(type); });
        denied([&] { heap.allocate(type); });
    }
    require(heap.heap().live_objects() == 0 && heap.heap().live_bytes() == 0);
    const auto safe = framework("System.Runtime.InteropServices", "SafeHandle");
    const auto safe_view = layouts.instance_shape(safe);
    require(safe_view.is_abstract() && safe_view.requires_lifetime());
    require(safe_view.size_bytes() == 14 && safe_view.reference_offsets().empty());
    require(safe_view.field_offsets() == Vector{0, 8, 12, 13});
    const auto source = framework("System.Diagnostics.Tracing", "EventSource");
    const auto log = framework("System.Buffers", "ArrayPoolEventSource");
    const auto event = layouts.instance_shape(source);
    require(event.size_bytes() == 168 && event.alignment_bytes() == 8);
    require(event.field_offsets() == Vector{0, 136, 152, 8, 16, 24, 140, 148, 149, 144, 120, 32, 40, 48, 128,
                                            56, 150, 64, 151, 72, 80, 88, 96, 104, 112});
    require(event.reference_offsets() == Vector{0, 8, 16, 24, 32, 40, 48, 56, 64, 72, 80, 88, 96, 104, 112});
    require(layouts.instance_shape(log).reference_offsets() == event.reference_offsets());
    require(layouts.instance_shape(log).field_offsets().empty());
    for (const auto owner : {safe, source}) {
        const auto shape = layouts.instance_shape(owner);
        const auto members = types.instance_fields(owner);
        require(members.size() == shape.field_offsets().size());
        for (unsigned i = 0; i < members.size(); ++i) {
            require(layouts.instance_offset(members[i]) == shape.field_offsets()[i]);
            denied([&] { layouts.field_offset(members[i]); });
        }
    }
    const auto node = framework("System.Threading", "ThreadBlockingInfo");
    denied([&] { layouts.instance_shape(node); });
    require(heap.heap().live_objects() == 0 && heap.heap().live_bytes() == 0);
    require(heap.heap().alive(heap.allocate(regular)));
}
}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 5);
        const auto a = read(argv[1]);
        const auto b = read(argv[2]);
        const auto c = read(argv[3]);
        const loader::FrameworkInput core(view(a), "win-x64", loader::FrameworkRole::CoreLib);
        const loader::FrameworkInput runtime(view(b), "win-x64", loader::FrameworkRole::Runtime);
        const metadata::CliImage dll(view(c));
        const auto d = read(argv[4]);
        const loader::FrameworkInput lists(view(d), "win-x64", loader::FrameworkRole::Collections);
        const BindingScope scope({&dll, &core.image(), &runtime.image(), &lists.image()}, {&core, &runtime, &lists});
        exercise(scope, true);
        exercise(scope, false);
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "Layout failure %08x %s\n", failure.token, failure.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
