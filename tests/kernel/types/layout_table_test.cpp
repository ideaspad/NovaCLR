#include "types/layout_table.h"

#include "loader/framework_input.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::types;
using loader::FrameworkInput;
using loader::FrameworkRole;
using metadata::CliImage;
using Id = std::uint32_t;
using Offsets = std::vector<Id>;

void check(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

template<class F>
void reject(Error code, F action) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == code) {
            return;
        }
        throw;
    }
    throw std::runtime_error("Expected layout rejection");
}

template<class F>
void reject_reason(Error code, std::string_view expected_reason, Id expected_token, F action) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == code &&
            std::string_view(failure.reason) == expected_reason &&
            (!expected_token || failure.token == expected_token)) {
            return;
        }
        throw;
    }
    throw std::runtime_error("Expected specific layout rejection");
}

std::vector<std::uint8_t> read(const std::filesystem::path& file) {
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    const auto size = input.tellg();
    check(size > 0 && size <= UINT32_MAX, "Invalid input size");
    std::vector<std::uint8_t> data(static_cast<std::size_t>(size));
    input.seekg(0);
    input.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(size));
    check(input.good(), "Incomplete input file");
    return data;
}

Bytes bytes(const std::vector<std::uint8_t>& data) {
    return {data.data(), static_cast<Id>(data.size())};
}

// The pinned fixture supplies the actual field and type tokens. No production
// layout code inspects the caller, IL offset, field name or test identity.
Id operand(const CliImage& cases, Id method, Id offset, std::uint8_t opcode) {
    const auto il = cases.body(method).il;
    check(offset < il.size && il.size - offset >= 5 && il.data[offset] == opcode,
          "Unexpected fixture instruction");
    const auto* p = il.data + offset + 1;
    return p[0] | (Id{p[1]} << 8) | (Id{p[2]} << 16) | (Id{p[3]} << 24);
}

TypeId nested_type(InstantiationTable& types, TypeId parent, const char* name) {
    const auto outer = types.type(parent).definition;
    const auto& scope = types.scope();
    const auto& tables = scope.image(outer.image).tables();
    for (Id row = 1; row <= tables.rows(2); ++row) {
        const Id token = 0x02000000 | row;
        if (tables.string(tables.column(token, 1)) == name && scope.enclosing({outer.image, token}) == outer.token) {
            return types.bind_type_in(parent, token);
        }
    }
    throw std::runtime_error("Missing nested type");
}

void check_cases(const BindingScope& scope) {
    InstantiationTable types(scope);
    LayoutTable layouts(types);
    InstantiationTable other(scope);
    check(layouts.belongs_to(types) && !layouts.belongs_to(other), "Layout table lost its scope");
    reject(Error::Unsupported, [&] { LayoutTable wrong(types, {4, 4}); });
    const auto& cases = scope.image(0);
    const auto token = cases.resolve_i32("Nova.Tests.KernelCases", "Interior", "i32(i32)");
    const auto entry = types.entry({0, token});
    const auto cell = types.bind_type(entry, operand(cases, token, 1, 0x8d));
    const auto field = types.bind_field(entry, operand(cases, token, 0x19, 0x7d));
    const auto id = types.bind_field(entry, operand(cases, token, 0x14, 0x7d));
    const auto node = types.field(field).value;
    check(types.field(field).owner == cell && types.field(id).owner == node,
          "Field lost its substituted owner");
    const auto& value = layouts.storage(cell);
    check(value.kind() == StorageKind::Value && value.reference_offsets() == Offsets{0} &&
          value.array_bytes(2, 16) == 16 && layouts.field_offset(field) == 0, "Cell<Node> layout");
    const auto& data = layouts.object_data(node);
    check(layouts.storage(node).kind() == StorageKind::Reference && data.kind() == StorageKind::ObjectData &&
          data.size_bytes() == 4 && data.reference_offsets().empty() && layouts.field_offset(id) == 0,
          "Node reference confused with its data");
    check(layouts.object_data(types.primitive(0x1c)).size_bytes() == 0, "Object payload");
    const auto argument = types.core_type("ExceptionArgument");
    check(layouts.storage(argument).kind() == StorageKind::Int32 &&
          layouts.field_offset(types.instance_fields(argument).at(0)) == 0, "Enum backing field");
    check(layouts.integer_element(argument) == 8 && layouts.integer_element(types.primitive(5)) == 5 &&
          layouts.integer_element(types.primitive(0x0c)) == 0 && !layouts.integer_element(cell) &&
          !layouts.integer_element(node), "Integer element classification");
    const auto& string = layouts.object_data(types.primitive(0x0e));
    check(string.size_bytes() == 6 && string.field_offsets() == Offsets{0, 4}, "String prefix");
    // The authenticated SR.Format overloads have auto-layout inline
    // buffers of three and four objects respectively in their first local.
    const auto sr = types.core_type("SR");
    for (Id n = 3; n <= 4; ++n) {
        const auto buffer = types.locals(types.declared_method(sr, 0x06001f55 + n)).at(0);
        const auto& layout = layouts.storage(buffer);
        check(layouts.inline_count(buffer, types.primitive(0x1c)) == n && layout.size_bytes() == n * 8 &&
              layout.rule() == LayoutRule::Auto && layout.reference_offsets().size() == n &&
              layout.reference_offsets().back() == 8 * (n - 1), "Incorrect inline reference buffer");
        reject(Error::Unsupported, [&] { layouts.inline_count(buffer, node); });
    }
    reject(Error::Unsupported, [&] { layouts.inline_count(cell, node); });
    const auto helpers = types.core_type("SpanHelpers");
    const auto core_index = scope.core_library().value();
    const auto core_module = types.module_type(core_index);
    const auto window_slots = [&](const char* ns, const char* name, Offsets expected) {
        const auto owner = types.bind_type_in(core_module, scope.find_type(core_index, ns, name).token);
        const auto& layout = layouts.object_data(owner);
        const auto& references = layout.reference_offsets();
        Offsets seen, reserved;
        for (auto candidate : types.instance_fields(owner)) {
            const auto& f = types.field(candidate);
            if (types.type(f.value).element != 0x0f) {
                reject(Error::Unsupported, [&] { layouts.resource_offset(candidate); });
                continue;
            }
            seen.push_back(f.definition.token);
            const auto position = layouts.resource_offset(candidate);
            check(position % 8 == 0 && position + 8 <= layout.size_bytes() &&
                  !std::binary_search(references.begin(), references.end(), position) &&
                  std::find(reserved.begin(), reserved.end(), position) == reserved.end(),
                  "Resource window slot overlaps a root or another word");
            reserved.push_back(position);
            reject(Error::Unsupported, [&] { layouts.storage(f.value); });
            reject(Error::Unsupported, [&] { layouts.field_offset(candidate); });
        }
        check(seen == expected, "Unexpected resource pointer fields");
    };
    window_slots("System.Resources", "ResourceReader", {0x04000838, 0x0400083a});
    window_slots("System.IO", "UnmanagedMemoryStream", {0x04001fb8});
    const auto assembly = types.bind_type_in(core_module,
        scope.find_type(core_index, "System.Reflection", "RuntimeAssembly").token);
    const auto manifest = nested_type(types, assembly, "ManifestResourceStream");
    const auto& manifest_layout = layouts.object_data(manifest);
    const auto& stream_layout = layouts.object_data(types.base_type(manifest));
    const auto& prefix = stream_layout.reference_offsets();
    check(manifest_layout.reference_offsets().size() == prefix.size() + 1 &&
          std::equal(prefix.begin(), prefix.end(), manifest_layout.reference_offsets().begin()) &&
          manifest_layout.reference_offsets().back() >= stream_layout.size_bytes(),
          "Manifest resource stream lost its inherited fields or assembly root");
    const auto untrusted = types.bind_type_in(core_module,
        scope.find_type(core_index, "System.Runtime.CompilerServices", "StackCrawlMarkHandle").token);
    reject(Error::Unsupported, [&] { layouts.resource_offset(types.instance_fields(untrusted).at(0)); });
    const auto& block = layouts.storage(nested_type(types, helpers, "Block16"));
    const auto& large = layouts.storage(nested_type(types, helpers, "Block64"));
    check(block.size_bytes() == 16 && large.size_bytes() == 64 && block.alignment_bytes() == 1 &&
          large.alignment_bytes() == 1 && block.field_offsets().empty() && large.reference_offsets().empty(),
          "Sequential opaque block size");
    const auto& overflow = layouts.object_data(types.core_type("OverflowException"));
    check(overflow.size_bytes() == 104 &&
          overflow.reference_offsets() == Offsets{0, 8, 16, 24, 32, 40, 48, 56, 64, 72},
          "Inherited exception payload");
    reject(Error::Unsupported, [&] { layouts.object_data(cell); });
    reject(Error::Unsupported, [&] { layouts.object_data(types.szarray(cell)); });
    reject(Error::Unsupported, [&] { layouts.storage(types.primitive(1)); });
    reject(Error::Unsupported, [&] { layouts.storage(types.byref(node)); });
    check(layouts.stack(types.byref(node)).borrow_offsets == Offsets{0}, "Missing byref owner");
    const auto statics = types.static_fields(types.method(entry).owner);
    check(!statics.empty(), "Expected static fixture field");
    reject(Error::BadArgument, [&] { layouts.field_offset(statics.front()); });

    const auto fill = cases.resolve_i32("Nova.Tests.KernelCases", "Fill", "i32(i32)");
    const auto array_fill = types.bind_method(types.entry({0, fill}), operand(cases, fill, 0x28, 0x28));
    const auto span = types.locals(array_fill).at(1);
    const auto& stack = layouts.stack(span);
    check(stack.layout.size_bytes() == 16 && stack.borrow_offsets == Offsets{0} &&
          stack.layout.reference_offsets().empty() && stack.layout.field_offsets() == Offsets{0, 8},
          "Span<T> borrow layout");
    reject(Error::Unsupported, [&] { layouts.storage(span); });
    // Separate .NET 10.0.14 x64 Unsafe.SizeOf/ByteOffset observations:
    // the nested span is placed after the ordinary references and scalars.
    const auto handler = scope.find_type(scope.core_library().value(), "System.Runtime.CompilerServices",
                                         "DefaultInterpolatedStringHandler");
    const auto nested = types.bind_type_in(types.core_type("Object"), handler.token);
    const auto& stack_only = layouts.stack(nested);
    check(stack_only.layout.size_bytes() == 40 && stack_only.layout.field_offsets() == Offsets{0, 8, 24, 16, 20} &&
          stack_only.layout.reference_offsets() == Offsets{0, 8} && stack_only.borrow_offsets == Offsets{24},
          "Nested stack borrow aliased an ordinary reference");
    reject(Error::Unsupported, [&] { layouts.storage(nested); });

    const auto dispatch = cases.resolve_i32("Nova.Tests.KernelCases", "Dispatch", "i32(i32)");
    const auto caller = types.entry({0, dispatch});
    const auto ctor = types.bind_method(caller, operand(cases, dispatch, 0, 0x73));
    const auto list = types.method(ctor).owner;
    const auto scalar_cell = types.locals(caller).at(1);
    check(types.type(scalar_cell).definition == types.type(cell).definition && scalar_cell != cell &&
          layouts.storage(scalar_cell).reference_offsets().empty() &&
          layouts.storage(scalar_cell).size_bytes() == 4, "Cell<T> cached by definition");
    const auto& list_data = layouts.object_data(list);
    check(list_data.reference_offsets() == Offsets{0} && list_data.field_offsets() == Offsets{0, 8, 12},
          "List<T> must own an element array and two integers");

    const auto definition = types.type(list).definition;
    const auto& tables = scope.image(definition.image).tables();
    const auto first = tables.column(definition.token, 5);
    const auto end = tables.column(definition.token + 1, 5);
    TypeId enumerator = 0;
    TypeId empty_iterator = 0;
    for (Id row = first; row < end; ++row) {
        const auto method = 0x06000000u | row;
        if (tables.string(tables.column(method, 3)) == "GetEnumerator") {
            enumerator = types.method(types.declared_method(list, method)).result;
        } else if (tables.string(tables.column(method, 3)) ==
                   "System.Collections.Generic.IEnumerable<T>.GetEnumerator") {
            const auto factory = types.declared_method(list, method);
            const auto empty_field = operand(scope.image(definition.image), method, 0x16, 0x7e);
            empty_iterator = types.field(types.bind_field(factory, empty_field)).value;
        }
    }
    check(enumerator && types.is_value_type(enumerator), "Missing public enumerator type");
    const auto& cursor = layouts.storage(enumerator);
    check(cursor.reference_offsets() == Offsets{0} && cursor.field_offsets() == Offsets{0, 8, 12, 16} &&
          cursor.size_bytes() == 24, "List<T>.Enumerator payload");
    // Planning Dispatch must include the empty path. The sealed subclass owns
    // one array reference after the two integers declared by its abstract base.
    check(empty_iterator != 0, "Missing empty enumerator");
    const auto abstract_base = types.base_type(empty_iterator);
    reject(Error::Unsupported, [&] { layouts.object_data(abstract_base); });
    const auto& empty = layouts.object_data(empty_iterator);
    const auto inherited = types.instance_fields(abstract_base);
    check(empty.size_bytes() == 16 && empty.field_offsets() == Offsets{8} &&
          empty.reference_offsets() == Offsets{8} && inherited.size() == 2 &&
          layouts.field_offset(inherited[0]) == 0 && layouts.field_offset(inherited[1]) == 4,
          "Abstract prefix missing from concrete enumerator");
    reject(Error::Unsupported, [&] { layouts.object_data(abstract_base); });
    check(&empty == &layouts.object_data(empty_iterator), "Abstract rejection poisoned derived entry");
    check(&value == &layouts.storage(cell) && &data == &layouts.object_data(node),
          "Layout was evicted or replaced after a failed lookup");
}

void check_novel(const BindingScope& scope) {
    InstantiationTable types(scope);
    LayoutTable layouts(types);
    const auto owner = types.module_type(0);
    const auto outer = types.bind_type_in(owner, scope.find_type(0, "Unrelated", "Exercises").token);
    const auto packet = nested_type(types, outer, "Packet");
    const auto& payload = layouts.storage(packet);
    check(payload.size_bytes() == 24 && payload.reference_offsets() == Offsets{8} &&
          payload.field_offsets() == Offsets{0, 8}, "Nested packet root or stride");
    const auto beacon = nested_type(types, outer, "Beacon");
    check(layouts.object_data(beacon).field_offsets() == Offsets{0, 4}, "Two-field object");
    const auto sparse = nested_type(types, outer, "Sparse");
    const auto& explicit_value = layouts.storage(sparse);
    check(explicit_value.size_bytes() == 24 && explicit_value.field_offsets() == Offsets{16, 4} &&
          explicit_value.array_bytes(2, 48) == 48, "Explicit value placement");
}

// Preserve the original image. Change one offset in a private copy and
// require refusal before publication, then repeat with the unmodified DLL.
void check_bad_explicit(std::vector<std::uint8_t> copy, const FrameworkInput& core,
                        const FrameworkInput& runtime, const FrameworkInput& collections) {
    const CliImage image(bytes(copy));
    const auto& tables = image.tables();
    check(tables.rows(16) == 2, "Expected two explicit offsets in the fixture");
    const Id entry = 0x10000001;
    const auto offset = tables.file_offset(entry, 0);
    for (Id i = 0; i < 4; ++i) {
        copy.at(offset + i) = 0xff;
    }
    const CliImage changed(bytes(copy));
    const BindingScope scope({&changed, &core.image(), &runtime.image(), &collections.image()},
                             {&core, &runtime, &collections});
    reject(Error::LimitExceeded, [&] { check_novel(scope); });
}

void check_vectors(const BindingScope& scope) {
    InstantiationTable types(scope);
    LayoutTable layouts(types);
    const auto core_index = scope.core_library().value();
    const auto core_caller = types.declared_method(types.primitive(0x1c), 0x060006eeu);
    const auto vec = [&](const char* name, TypeId arg) {
        const auto def = scope.find_type(core_index, "System.Runtime.Intrinsics", name);
        check(def.token != 0, "Missing CoreLib vector definition");
        return types.construct_unary(types.bind_type_token(core_caller, def.token), arg);
    };
    const auto verify_vec = [&](const char* name, TypeId arg, Id expected_size, Offsets expected_offsets) {
        const auto id = vec(name, arg);
        const auto& layout = layouts.storage(id);
        check(layout.kind() == StorageKind::Value && layout.rule() == LayoutRule::Sequential &&
              layout.size_bytes() == expected_size && layout.alignment_bytes() == expected_size &&
              layout.field_offsets() == expected_offsets && layout.reference_offsets().empty() &&
              layout.array_bytes(2, expected_size * 4) == expected_size * 2 &&
              layouts.finalizer_method(id) == 0,
              "Unexpected intrinsic vector layout");
        return &layout;
    };

    const auto i32 = types.primitive(0x08);
    const auto u8 = types.primitive(0x05);
    const auto f64 = types.primitive(0x0d);
    const auto nint = types.primitive(0x18);
    verify_vec("Vector64`1", i32, 8, {0});
    verify_vec("Vector128`1", i32, 16, {0, 8});
    const auto* v256 = verify_vec("Vector256`1", i32, 32, {0, 16});
    verify_vec("Vector256`1", f64, 32, {0, 16});
    const auto* v512 = verify_vec("Vector512`1", i32, 64, {0, 32});
    verify_vec("Vector512`1", u8, 64, {0, 32});
    verify_vec("Vector512`1", nint, 64, {0, 32});

    const auto byte_leaf = ManagedLayout::primitive({8, 8}, StorageKind::Byte);
    const auto seq256 = ManagedLayout::aggregate({8, 8}, {&byte_leaf, v256, &byte_leaf}, LayoutRule::Sequential);
    check(seq256.size_bytes() == 96 && seq256.alignment_bytes() == 32 &&
          seq256.field_offsets() == Offsets{0, 32, 64}, "Sequential Vector256<T> wrapper layout");
    const auto seq512 = ManagedLayout::aggregate({8, 8}, {&byte_leaf, v512, &byte_leaf}, LayoutRule::Sequential);
    check(seq512.size_bytes() == 192 && seq512.alignment_bytes() == 64 &&
          seq512.field_offsets() == Offsets{0, 64, 128}, "Sequential Vector512<T> wrapper layout");
    const auto packed512 = ManagedLayout::aggregate({8, 8}, {&byte_leaf, v512, &byte_leaf}, LayoutRule::Sequential, 8);
    check(packed512.size_bytes() == 80 && packed512.alignment_bytes() == 8 &&
          packed512.field_offsets() == Offsets{0, 8, 72}, "Packed Vector512<T> wrapper layout");

    reject(Error::Unsupported, [&] { ManagedLayout::aggregate({8, 8}, {v256}, LayoutRule::Auto); });
    reject(Error::Unsupported, [&] { ManagedLayout::aggregate({8, 8}, {v512}, LayoutRule::Auto); });
    reject(Error::Unsupported, [&] { ManagedLayout::explicit_value({8, 8}, {v256}, {0}, 0, 32); });
    reject(Error::Unsupported, [&] { ManagedLayout::explicit_value({8, 8}, {v512}, {0}, 0, 64); });

    // Non-numeric elements must remain rejected for Vector256/Vector512.
    const auto decimal = types.core_type("Decimal");
    for (const char* name : {"Vector256`1", "Vector512`1"}) {
        for (const TypeId bad_elem : {types.primitive(0x1c), types.primitive(0x0e),
                                      types.primitive(0x02), types.primitive(0x03), decimal}) {
            reject(Error::Unsupported, [&] { layouts.storage(vec(name, bad_elem)); });
        }
    }
}

void check_corelib_finalizers(const BindingScope& scope) {
    InstantiationTable types(scope);
    LayoutTable layouts(types);
    const auto core_index = scope.core_library().value();
    const auto core_module = types.module_type(core_index);
    const auto core_caller = types.declared_method(types.primitive(0x1c), 0x060006eeu);
    const auto core_type = [&](const char* ns, const char* name) {
        const auto def = scope.find_type(core_index, ns, name);
        check(def.token != 0, "Missing CoreLib type");
        return types.bind_type_in(core_module, def.token);
    };

    // Non-finalizable classes, value types, primitives, and SZ-arrays return 0.
    const auto obj = types.primitive(0x1c);
    const auto str = types.primitive(0x0e);
    const auto overflow = types.core_type("OverflowException");
    const auto dep_handle = core_type("System.Runtime", "DependentHandle");
    const auto gc_handle = core_type("System.Runtime.InteropServices", "GCHandle");
    check(layouts.finalizer_method(obj) == 0 && layouts.finalizer_method(str) == 0 &&
          layouts.finalizer_method(overflow) == 0 && layouts.finalizer_method(dep_handle) == 0 &&
          layouts.finalizer_method(gc_handle) == 0 && layouts.finalizer_method(types.primitive(0x08)) == 0 &&
          layouts.finalizer_method(types.szarray(obj)) == 0,
          "Unexpected finalizer on non-finalizable CoreLib type");
    const auto non_fin = layouts.finalizable_object_data(overflow);
    check(non_fin.finalizer == 0 && &non_fin.layout == &layouts.object_data(overflow) &&
          !layouts.instance_shape(overflow).requires_lifetime() &&
          layouts.instance_shape(overflow).finalizer_method() == 0,
          "Non-finalizable opt-in layout mismatch");

    // Non-class, open, interface, void, and byref types reject finalizer lookup.
    const auto wr1_def = scope.find_type(core_index, "System", "WeakReference`1");
    const auto open_wr1 = types.bind_type_token(core_caller, wr1_def.token);
    const auto disposable = core_type("System", "IDisposable");
    reject(Error::Unsupported, [&] { layouts.finalizer_method(types.primitive(0x01)); });
    reject(Error::Unsupported, [&] { layouts.finalizer_method(types.byref(obj)); });
    reject(Error::Unsupported, [&] { layouts.finalizer_method(open_wr1); });
    reject(Error::Unsupported, [&] { layouts.finalizer_method(disposable); });
    reject(Error::Unsupported, [&] { layouts.finalizable_object_data(dep_handle); });
    reject(Error::Unsupported, [&] { layouts.finalizable_object_data(types.szarray(obj)); });
    reject(Error::Unsupported, [&] { layouts.finalizable_object_data(disposable); });

    // Concrete finalizable class: System.WeakReference (0x06002b21).
    const auto wr = core_type("System", "WeakReference");
    const auto wr_fin = layouts.finalizer_method(wr);
    const auto wr_field = types.instance_fields(wr).at(0);
    check(wr_fin != 0 && types.method(wr_fin).definition.token == 0x06002b21u &&
          types.method(wr_fin).owner == wr, "WeakReference finalizer mismatch");
    reject_reason(Error::Unsupported, "Finalizable object requires lifetime services", 0x06002b21u,
                  [&] { layouts.object_data(wr); });
    reject_reason(Error::Unsupported, "Finalizable object requires lifetime services", 0x06002b21u,
                  [&] { layouts.field_offset(wr_field); });
    const auto wr_opt = layouts.finalizable_object_data(wr);
    check(wr_opt.finalizer == wr_fin && wr_opt.layout.size_bytes() == 8 &&
          wr_opt.layout.alignment_bytes() == 8 && wr_opt.layout.reference_offsets().empty() &&
          layouts.finalizable_field_offset(wr_field) == 0 &&
          &wr_opt.layout == &layouts.finalizable_object_data(wr).layout,
          "WeakReference opt-in layout mismatch");
    // Opt-in access must never weaken default refusal on object_data / field_offset.
    reject_reason(Error::Unsupported, "Finalizable object requires lifetime services", 0x06002b21u,
                  [&] { layouts.object_data(wr); });
    reject_reason(Error::Unsupported, "Finalizable object requires lifetime services", 0x06002b21u,
                  [&] { layouts.field_offset(wr_field); });
    const auto wr_shape = layouts.instance_shape(wr);
    check(!wr_shape.is_abstract() && wr_shape.requires_lifetime() && wr_shape.finalizer_method() == wr_fin &&
          layouts.instance_offset(wr_field) == 0, "WeakReference instance shape mismatch");

    // Closed generic finalizable classes yield distinct closed MethodIds.
    const auto wr_str = types.construct_unary(open_wr1, str);
    const auto wr_obj = types.construct_unary(open_wr1, obj);
    const auto fin_str = layouts.finalizer_method(wr_str);
    const auto fin_obj = layouts.finalizer_method(wr_obj);
    check(fin_str != 0 && fin_obj != 0 && fin_str != fin_obj &&
          types.method(fin_str).definition.token == 0x06002b2bu &&
          types.method(fin_obj).definition.token == 0x06002b2bu &&
          types.method(fin_str).owner == wr_str && types.method(fin_obj).owner == wr_obj,
          "Closed generic WeakReference<T> finalizer mismatch");
    reject_reason(Error::Unsupported, "Finalizable object requires lifetime services", 0x06002b2bu,
                  [&] { layouts.object_data(wr_str); });
    check(layouts.finalizable_object_data(wr_str).finalizer == fin_str &&
          layouts.finalizable_object_data(wr_obj).finalizer == fin_obj,
          "Closed generic WeakReference<T> opt-in layout mismatch");

    // Abstract base + abstract override + concrete override hierarchy:
    // CriticalFinalizerObject (0x06004e13) <- SafeHandle (0x06007e7d) & Gen2GcCallback (0x0600137d).
    const auto cfo = core_type("System.Runtime.ConstrainedExecution", "CriticalFinalizerObject");
    const auto safe_handle = core_type("System.Runtime.InteropServices", "SafeHandle");
    const auto gen2 = core_type("System", "Gen2GcCallback");
    const auto fin_cfo = layouts.finalizer_method(cfo);
    const auto fin_safe = layouts.finalizer_method(safe_handle);
    const auto fin_gen2 = layouts.finalizer_method(gen2);
    check(types.method(fin_cfo).definition.token == 0x06004e13u &&
          types.method(fin_safe).definition.token == 0x06007e7du &&
          types.method(fin_gen2).definition.token == 0x0600137du,
          "CriticalFinalizerObject hierarchy finalizer tokens");
    check(layouts.instance_shape(cfo).is_abstract() &&
          layouts.instance_shape(cfo).finalizer_method() == fin_cfo &&
          layouts.instance_shape(safe_handle).is_abstract() &&
          layouts.instance_shape(safe_handle).finalizer_method() == fin_safe,
          "Abstract finalizable shape mismatch");
    reject(Error::Unsupported, [&] { layouts.finalizable_object_data(cfo); });
    reject(Error::Unsupported, [&] { layouts.finalizable_object_data(safe_handle); });
    const auto safe_fields = types.instance_fields(safe_handle);
    check(safe_fields.size() == 4 && layouts.finalizable_field_offset(safe_fields[0]) == 0 &&
          layouts.finalizable_field_offset(safe_fields[3]) == 13, "SafeHandle opt-in field offsets");
    reject_reason(Error::Unsupported, "Finalizable object requires lifetime services", 0x06007e7du,
                  [&] { layouts.field_offset(safe_fields[0]); });
    check(layouts.finalizable_object_data(gen2).finalizer == fin_gen2, "Gen2GcCallback opt-in layout");
    reject_reason(Error::Unsupported, "Finalizable object requires lifetime services", 0x0600137du,
                  [&] { layouts.object_data(gen2); });

    // Inherited finalizer over a class with modreq(IsVolatile) fields:
    // ArrayPoolEventSource -> EventSource (0x06009b2e).
    const auto event_source = core_type("System.Diagnostics.Tracing", "EventSource");
    const auto pool_source = core_type("System.Buffers", "ArrayPoolEventSource");
    const auto fin_es = layouts.finalizer_method(event_source);
    const auto fin_apes = layouts.finalizer_method(pool_source);
    check(fin_es != 0 && fin_es == fin_apes &&
          types.method(fin_es).definition.token == 0x06009b2eu &&
          types.method(fin_es).owner == event_source,
          "Inherited EventSource finalizer mismatch");
    reject_reason(Error::Unsupported, "Finalizable object requires lifetime services", 0x06009b2eu,
                  [&] { layouts.object_data(event_source); });
    reject_reason(Error::Unsupported, "Finalizable object requires lifetime services", 0x06009b2eu,
                  [&] { layouts.object_data(pool_source); });
    check(layouts.instance_shape(pool_source).requires_lifetime() &&
          layouts.instance_shape(pool_source).finalizer_method() == fin_es,
          "ArrayPoolEventSource instance shape finalizer");
}

// Compact in-memory ECMA-335 PE32+ builder for deterministic finalizer edge
// cases and malformed override tests without invoking an external compiler.
struct SynthPe {
    struct TypeRefRow { Id scope; Id name; Id ns; };
    struct TypeDefRow { Id flags; Id name; Id ns; Id extends; Id field_list; Id method_list; };
    struct FieldRow { Id flags; Id name; Id sig; };
    struct MethodRow { Id rva; Id impl_flags; Id flags; Id name; Id sig; };
    struct InterfaceImplRow { Id cls; Id iface; };
    struct MemberRefRow { Id cls; Id name; Id sig; };
    struct MethodImplRow { Id cls; Id body; Id decl; };

    std::vector<std::uint8_t> strings{0};
    std::vector<std::uint8_t> blobs{0};
    std::vector<TypeRefRow> type_refs;
    std::vector<TypeDefRow> type_defs;
    std::vector<FieldRow> fields;
    std::vector<MethodRow> methods;
    std::vector<InterfaceImplRow> iface_impls;
    std::vector<MemberRefRow> member_refs;
    std::vector<MethodImplRow> method_impls;

    Id core_major = 0, core_minor = 0, core_build = 0, core_rev = 0;
    Id core_name = 0, core_pkt = 0;
    Id obj_ref = 0;
    Id obj_finalize_ref = 0;

    static constexpr Id tiny_body_rva = 0x2048u;

    explicit SynthPe(const FrameworkInput& core) {
        const auto& ct = core.image().tables();
        core_major = ct.column(0x20000001u, 1);
        core_minor = ct.column(0x20000001u, 2);
        core_build = ct.column(0x20000001u, 3);
        core_rev = ct.column(0x20000001u, 4);
        core_name = add_string(ct.string(ct.column(0x20000001u, 7)));
        const auto tok = core.token();
        core_pkt = add_blob({tok.begin(), tok.end()});
        // Row 1 of TypeDef is always <Module>.
        type_defs.push_back({0, add_string("<Module>"), 0, 0, 1, 1});
        // TypeRef 1: System.Object in AssemblyRef 1 (CoreLib).
        obj_ref = add_type_ref((1u << 2) | 2u, "System", "Object");
        // MemberRef 1: instance void System.Object::Finalize()
        obj_finalize_ref = add_member_ref((obj_ref << 3) | 1u, "Finalize", {0x20, 0x00, 0x01});
    }

    Id add_string(std::string_view text) {
        if (text.empty()) {
            return 0;
        }
        const auto pos = static_cast<Id>(strings.size());
        strings.insert(strings.end(), text.begin(), text.end());
        strings.push_back(0);
        return pos;
    }

    Id add_blob(std::initializer_list<std::uint8_t> data) {
        return add_blob(std::vector<std::uint8_t>(data));
    }

    Id add_blob(const std::vector<std::uint8_t>& data) {
        if (data.empty()) {
            return 0;
        }
        check(data.size() < 128, "Synthetic blob length");
        const auto pos = static_cast<Id>(blobs.size());
        blobs.push_back(static_cast<std::uint8_t>(data.size()));
        blobs.insert(blobs.end(), data.begin(), data.end());
        return pos;
    }

    Id add_type_ref(Id scope_coded, std::string_view ns, std::string_view name) {
        type_refs.push_back({scope_coded, add_string(name), add_string(ns)});
        return static_cast<Id>(type_refs.size());
    }

    Id add_member_ref(Id cls_coded, std::string_view name, std::initializer_list<std::uint8_t> sig) {
        member_refs.push_back({cls_coded, add_string(name), add_blob(sig)});
        return static_cast<Id>(member_refs.size());
    }

    Id begin_type(std::string_view name, Id flags, Id extends_coded) {
        type_defs.push_back({flags, add_string(name), add_string("Synth"), extends_coded,
                             static_cast<Id>(fields.size() + 1), static_cast<Id>(methods.size() + 1)});
        return static_cast<Id>(type_defs.size());
    }

    Id add_field(std::string_view name, std::initializer_list<std::uint8_t> sig, Id flags = 0x0006u) {
        fields.push_back({flags, add_string(name), add_blob(sig)});
        return static_cast<Id>(fields.size());
    }

    Id add_method(std::string_view name, Id flags, std::initializer_list<std::uint8_t> sig,
                  Id rva = tiny_body_rva, Id impl_flags = 0) {
        methods.push_back({rva, impl_flags, flags, add_string(name), add_blob(sig)});
        return static_cast<Id>(methods.size());
    }

    void add_interface_impl(Id cls_rid, Id iface_typedef_rid) {
        iface_impls.push_back({cls_rid, (iface_typedef_rid << 2) | 0u});
    }

    void add_method_impl(Id cls_rid, Id body_coded, Id decl_coded) {
        method_impls.push_back({cls_rid, body_coded, decl_coded});
    }

    static Id coded_def(Id rid) { return (rid << 1) | 0u; }
    static Id coded_ref(Id rid) { return (rid << 1) | 1u; }
    static Id extends_def(Id rid) { return (rid << 2) | 0u; }
    static Id extends_ref(Id rid) { return (rid << 2) | 1u; }

    std::vector<std::uint8_t> build() {
        std::vector<std::uint8_t> str = strings;
        std::vector<std::uint8_t> blb = blobs;
        const auto mod_str = static_cast<Id>(str.size());
        const char* mod_name = "Synth.dll";
        str.insert(str.end(), mod_name, mod_name + std::strlen(mod_name) + 1);
        const auto simple_name = static_cast<Id>(str.size());
        const char* an = "Synth";
        str.insert(str.end(), an, an + std::strlen(an) + 1);

        auto sorted_impls = method_impls;
        std::sort(sorted_impls.begin(), sorted_impls.end(),
                  [](const MethodImplRow& a, const MethodImplRow& b) { return a.cls < b.cls; });
        auto sorted_ifaces = iface_impls;
        std::sort(sorted_ifaces.begin(), sorted_ifaces.end(),
                  [](const InterfaceImplRow& a, const InterfaceImplRow& b) { return a.cls < b.cls; });

        std::vector<std::uint8_t> tbl;
        const auto put = [](std::vector<std::uint8_t>& out, std::uint64_t v, std::size_t n) {
            for (std::size_t i = 0; i < n; ++i) {
                out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
            }
        };
        const auto pad4 = [](std::vector<std::uint8_t>& out) {
            while (out.size() % 4) out.push_back(0);
        };

        std::uint64_t valid = (1ull << 0) | (1ull << 2) | (1ull << 32) | (1ull << 35);
        if (!type_refs.empty()) valid |= 1ull << 1;
        if (!fields.empty()) valid |= 1ull << 4;
        if (!methods.empty()) valid |= 1ull << 6;
        if (!sorted_ifaces.empty()) valid |= 1ull << 9;
        if (!member_refs.empty()) valid |= 1ull << 10;
        if (!sorted_impls.empty()) valid |= 1ull << 25;

        put(tbl, 0, 4);              // Reserved
        put(tbl, 0x01000002u, 4);    // Major=2, Minor=0, HeapSizes=0, Reserved=1
        put(tbl, valid, 8);          // Valid
        put(tbl, valid, 8);          // Sorted

        // Row counts in ascending table order.
        put(tbl, 1, 4);
        if (!type_refs.empty()) put(tbl, type_refs.size(), 4);
        put(tbl, type_defs.size(), 4);
        if (!fields.empty()) put(tbl, fields.size(), 4);
        if (!methods.empty()) put(tbl, methods.size(), 4);
        if (!sorted_ifaces.empty()) put(tbl, sorted_ifaces.size(), 4);
        if (!member_refs.empty()) put(tbl, member_refs.size(), 4);
        if (!sorted_impls.empty()) put(tbl, sorted_impls.size(), 4);
        put(tbl, 1, 4);  // Assembly
        put(tbl, 1, 4);  // AssemblyRef

        // Table 0: Module
        put(tbl, 0, 2); put(tbl, mod_str, 2); put(tbl, 1, 2); put(tbl, 0, 2); put(tbl, 0, 2);
        // Table 1: TypeRef
        for (const auto& r : type_refs) {
            put(tbl, r.scope, 2); put(tbl, r.name, 2); put(tbl, r.ns, 2);
        }
        // Table 2: TypeDef
        for (const auto& r : type_defs) {
            put(tbl, r.flags, 4); put(tbl, r.name, 2); put(tbl, r.ns, 2);
            put(tbl, r.extends, 2); put(tbl, r.field_list, 2); put(tbl, r.method_list, 2);
        }
        // Table 4: Field
        for (const auto& r : fields) {
            put(tbl, r.flags, 2); put(tbl, r.name, 2); put(tbl, r.sig, 2);
        }
        // Table 6: MethodDef
        for (const auto& r : methods) {
            put(tbl, r.rva, 4); put(tbl, r.impl_flags, 2); put(tbl, r.flags, 2);
            put(tbl, r.name, 2); put(tbl, r.sig, 2); put(tbl, 1, 2);
        }
        // Table 9: InterfaceImpl
        for (const auto& r : sorted_ifaces) {
            put(tbl, r.cls, 2); put(tbl, r.iface, 2);
        }
        // Table 10: MemberRef
        for (const auto& r : member_refs) {
            put(tbl, r.cls, 2); put(tbl, r.name, 2); put(tbl, r.sig, 2);
        }
        // Table 25: MethodImpl
        for (const auto& r : sorted_impls) {
            put(tbl, r.cls, 2); put(tbl, r.body, 2); put(tbl, r.decl, 2);
        }
        // Table 32: Assembly
        put(tbl, 0x8004u, 4); put(tbl, 1, 2); put(tbl, 0, 2); put(tbl, 0, 2); put(tbl, 0, 2);
        put(tbl, 0, 4); put(tbl, 0, 2); put(tbl, simple_name, 2); put(tbl, 0, 2);
        // Table 35: AssemblyRef (CoreLib)
        put(tbl, core_major, 2); put(tbl, core_minor, 2); put(tbl, core_build, 2); put(tbl, core_rev, 2);
        put(tbl, 0, 4); put(tbl, core_pkt, 2); put(tbl, core_name, 2); put(tbl, 0, 2); put(tbl, 0, 2);
        pad4(tbl);
        pad4(str);
        pad4(blb);

        // Metadata root (BSJB) + 5 streams.
        std::vector<std::uint8_t> meta;
        put(meta, 0x424a5342u, 4);
        put(meta, 1, 2); put(meta, 1, 2); put(meta, 0, 4);
        put(meta, 12, 4);
        const char ver[12] = "v4.0.30319\0";
        meta.insert(meta.end(), ver, ver + 12);
        put(meta, 0, 2); put(meta, 5, 2);

        const auto add_header = [&](const char* name) {
            const auto pos = static_cast<Id>(meta.size());
            put(meta, 0, 8);
            while (*name) meta.push_back(static_cast<std::uint8_t>(*name++));
            meta.push_back(0);
            pad4(meta);
            return pos;
        };
        const Id h_tbl = add_header("#~");
        const Id h_str = add_header("#Strings");
        const Id h_blb = add_header("#Blob");
        const Id h_gid = add_header("#GUID");
        const Id h_us = add_header("#US");

        const auto patch32 = [](std::vector<std::uint8_t>& buf, std::size_t at, Id v) {
            for (std::size_t i = 0; i < 4; ++i) buf.at(at + i) = static_cast<std::uint8_t>(v >> (8 * i));
        };
        const auto emit_stream = [&](Id header, const std::vector<std::uint8_t>& data) {
            const auto start = static_cast<Id>(meta.size());
            meta.insert(meta.end(), data.begin(), data.end());
            pad4(meta);
            patch32(meta, header, start);
            patch32(meta, header + 4, static_cast<Id>(meta.size()) - start);
        };
        emit_stream(h_tbl, tbl);
        emit_stream(h_str, str);
        emit_stream(h_blb, blb);
        emit_stream(h_gid, {0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88,
                            0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff, 0x01});
        emit_stream(h_us, {0, 0, 0, 0});

        // Build minimal PE32+ image with 1 section (.text at RVA 0x2000, file offset 0x200).
        const Id text_unaligned = 80u + static_cast<Id>(meta.size());
        const Id text_raw = (text_unaligned + 0x1ffu) & ~0x1ffu;
        const Id image_size = 0x2000u + ((text_raw + 0x1fffu) & ~0x1fffu);
        std::vector<std::uint8_t> pe(0x200u + text_raw, 0);
        const auto w16 = [&](std::size_t at, std::uint16_t v) {
            pe[at] = static_cast<std::uint8_t>(v);
            pe[at + 1] = static_cast<std::uint8_t>(v >> 8);
        };
        const auto w32 = [&](std::size_t at, Id v) { patch32(pe, at, v); };

        // DOS + PE headers
        w16(0, 0x5a4du);
        w32(60, 0x80u);
        w32(0x80, 0x00004550u);
        w16(0x84, 0x8664u);
        w16(0x86, 1u);
        w16(0x94, 240u);
        w16(0x96, 0x2002u);
        // Optional header (PE32+) at 0x98
        w16(0x98, 0x20bu);
        w32(0x98 + 32, 0x2000u);
        w32(0x98 + 36, 0x200u);
        w32(0x98 + 56, image_size);
        w32(0x98 + 60, 0x200u);
        w32(0x98 + 108, 16u);
        w32(0x98 + 112 + 14 * 8, 0x2000u);
        w32(0x98 + 112 + 14 * 8 + 4, 72u);
        // Section header .text at 0x188
        std::memcpy(&pe[0x188], ".text", 5);
        w32(0x188 + 8, text_unaligned);
        w32(0x188 + 12, 0x2000u);
        w32(0x188 + 16, text_raw);
        w32(0x188 + 20, 0x200u);
        w32(0x188 + 36, 0x60000020u);
        // CLI header at file offset 0x200 (RVA 0x2000)
        w32(0x200, 72u);
        w16(0x204, 2u);
        w16(0x206, 5u);
        w32(0x208, 0x2050u);
        w32(0x20c, static_cast<Id>(meta.size()));
        w32(0x210, 1u);
        // Tiny IL body at file offset 0x248 (RVA 0x2048): 1-byte body `ret`
        pe[0x248] = 0x06u;
        pe[0x249] = 0x2au;
        // Metadata at file offset 0x250 (RVA 0x2050)
        std::memcpy(&pe[0x250], meta.data(), meta.size());
        return pe;
    }
};

void check_synthetic_finalizers(const FrameworkInput& core, const FrameworkInput& runtime,
                                const FrameworkInput& collections) {
    constexpr Id pub_cls = 0x00000001u;
    constexpr Id pub_abs = 0x00000081u;
    constexpr Id pub_iface = 0x000000a1u;
    constexpr Id fam_virt = 0x00c4u;        // family virtual hidebysig
    constexpr Id fam_virt_new = 0x01c4u;    // family virtual newslot hidebysig
    constexpr Id fam_virt_fin = 0x00e4u;    // family virtual final hidebysig
    constexpr Id fam_virt_abs = 0x04c4u;    // family virtual abstract hidebysig
    constexpr Id priv_virt_new = 0x01c1u;   // private virtual newslot hidebysig
    constexpr Id priv_virt_fin = 0x01e1u;   // private virtual final newslot hidebysig
    constexpr Id pub_virt_new = 0x01c6u;    // public virtual newslot hidebysig
    constexpr Id pub_stat = 0x0096u;        // public static hidebysig
    constexpr Id pub_inst = 0x0086u;        // public hidebysig (non-virtual)
    constexpr Id priv_reuse = 0x00c1u;      // private virtual hidebysig (reuse-slot)
    constexpr Id pinvoke_virt = 0x20c4u;    // family virtual pinvoke hidebysig

    // Positive suite: all valid ECMA-335 inheritance, explicit MethodImpl,
    // newslot hiding, interface non-finalizer, and abstract re-abstraction forms.
    {
        SynthPe pe(core);
        const Id obj_ext = SynthPe::extends_ref(pe.obj_ref);
        const Id obj_fin = SynthPe::coded_ref(pe.obj_finalize_ref);

        const Id t_implicit = pe.begin_type("Implicit", pub_cls, obj_ext);
        pe.add_field("x", {0x06, 0x08});
        const Id m_implicit = pe.add_method("Finalize", fam_virt, {0x20, 0x00, 0x01});

        const Id t_explicit_cs = pe.begin_type("ExplicitCs", pub_cls, obj_ext);
        const Id m_explicit_cs = pe.add_method("Finalize", fam_virt, {0x20, 0x00, 0x01});
        pe.add_method_impl(t_explicit_cs, SynthPe::coded_def(m_explicit_cs), obj_fin);

        const Id t_inherited = pe.begin_type("Inherited", pub_cls, SynthPe::extends_def(t_implicit));
        pe.add_field("y", {0x06, 0x08});

        const Id t_renamed = pe.begin_type("RenamedOverride", pub_cls, obj_ext);
        const Id m_renamed = pe.add_method("MyCleanup", priv_virt_fin, {0x20, 0x00, 0x01});
        pe.add_method_impl(t_renamed, SynthPe::coded_def(m_renamed), obj_fin);

        const Id t_renamed_base = pe.begin_type("RenamedBase", pub_cls, obj_ext);
        const Id m_renamed_base = pe.add_method("BaseCleanup", priv_virt_new, {0x20, 0x00, 0x01});
        pe.add_method_impl(t_renamed_base, SynthPe::coded_def(m_renamed_base), obj_fin);

        const Id t_override_mid = pe.begin_type("OverrideIntermediate", pub_cls, SynthPe::extends_def(t_renamed_base));
        const Id m_override_mid = pe.add_method("ChildCleanup", priv_virt_new, {0x20, 0x00, 0x01});
        pe.add_method_impl(t_override_mid, SynthPe::coded_def(m_override_mid), SynthPe::coded_def(m_renamed_base));

        const Id t_overload = pe.begin_type("Overload", pub_cls, obj_ext);
        pe.add_method("Finalize", pub_virt_new, {0x20, 0x01, 0x01, 0x08});

        const Id t_static = pe.begin_type("StaticFin", pub_cls, obj_ext);
        pe.add_method("Finalize", pub_stat, {0x00, 0x00, 0x01});

        const Id t_nonvirt = pe.begin_type("NonVirtualFin", pub_cls, obj_ext);
        pe.add_method("Finalize", pub_inst, {0x20, 0x00, 0x01});

        const Id t_newslot = pe.begin_type("NewSlotBase", pub_cls, obj_ext);
        pe.add_method("Finalize", fam_virt_new, {0x20, 0x00, 0x01});

        const Id t_after_newslot = pe.begin_type("ImplicitAfterNewSlot", pub_cls, SynthPe::extends_def(t_newslot));
        pe.add_method("Finalize", fam_virt, {0x20, 0x00, 0x01});

        const Id t_explicit_after_newslot = pe.begin_type("ExplicitAfterNewSlot", pub_cls, SynthPe::extends_def(t_newslot));
        const Id m_explicit_after_newslot = pe.add_method("Clean", priv_virt_new, {0x20, 0x00, 0x01});
        pe.add_method_impl(t_explicit_after_newslot, SynthPe::coded_def(m_explicit_after_newslot), obj_fin);

        const Id t_iface = pe.begin_type("ICustom", pub_iface, 0);
        const Id m_iface_fin = pe.add_method("Finalize", 0x05c6u, {0x20, 0x00, 0x01}, 0);

        const Id t_impl_iface = pe.begin_type("ImplInterface", pub_cls, obj_ext);
        const Id m_impl_iface = pe.add_method("ICustomFinalize", priv_virt_fin, {0x20, 0x00, 0x01});
        pe.add_interface_impl(t_impl_iface, t_iface);
        pe.add_method_impl(t_impl_iface, SynthPe::coded_def(m_impl_iface), SynthPe::coded_def(m_iface_fin));

        const Id t_abs_fin = pe.begin_type("AbstractFin", pub_abs, SynthPe::extends_def(t_implicit));
        const Id m_abs_fin = pe.add_method("Finalize", fam_virt_abs, {0x20, 0x00, 0x01}, 0);

        const Id t_concrete_after_abs = pe.begin_type("ConcreteAfterAbstract", pub_cls, SynthPe::extends_def(t_abs_fin));
        const Id m_concrete_after_abs = pe.add_method("Finalize", fam_virt, {0x20, 0x00, 0x01});

        const auto image_bytes = pe.build();
        const CliImage image(bytes(image_bytes));
        const BindingScope scope({&image, &core.image(), &runtime.image(), &collections.image()},
                                 {&core, &runtime, &collections});
        InstantiationTable types(scope);
        LayoutTable layouts(types);
        const auto mod = types.module_type(0);
        const auto td = [&](Id rid) { return types.bind_type_in(mod, 0x02000000u | rid); };
        const auto md_tok = [&](TypeId owner) {
            const auto m = layouts.finalizer_method(owner);
            return m ? types.method(m).definition.token : 0u;
        };

        const auto implicit_t = td(t_implicit);
        check(md_tok(implicit_t) == (0x06000000u | m_implicit), "Implicit finalizer");
        reject_reason(Error::Unsupported, "Finalizable object requires lifetime services",
                      0x06000000u | m_implicit, [&] { layouts.object_data(implicit_t); });
        const auto imp_opt = layouts.finalizable_object_data(implicit_t);
        check(imp_opt.layout.size_bytes() == 4 &&
              types.method(imp_opt.finalizer).definition.token == (0x06000000u | m_implicit) &&
              layouts.finalizable_field_offset(types.instance_fields(implicit_t).at(0)) == 0,
              "Implicit finalizable layout");
        reject_reason(Error::Unsupported, "Finalizable object requires lifetime services",
                      0x06000000u | m_implicit, [&] { layouts.object_data(implicit_t); });

        check(md_tok(td(t_explicit_cs)) == (0x06000000u | m_explicit_cs), "Explicit C# finalizer");
        const auto inherited_t = td(t_inherited);
        check(md_tok(inherited_t) == (0x06000000u | m_implicit) &&
              layouts.finalizable_object_data(inherited_t).layout.size_bytes() == 8,
              "Inherited finalizer");
        check(md_tok(td(t_renamed)) == (0x06000000u | m_renamed), "Renamed MethodImpl finalizer");
        check(md_tok(td(t_override_mid)) == (0x06000000u | m_override_mid), "Intermediate MethodImpl finalizer");

        for (const Id non_fin_rid : {t_overload, t_static, t_nonvirt, t_newslot, t_after_newslot, t_impl_iface}) {
            const auto id = td(non_fin_rid);
            check(layouts.finalizer_method(id) == 0 && !layouts.instance_shape(id).requires_lifetime(),
                  "Non-finalizer misclassified");
            check(layouts.object_data(id).size_bytes() == 0, "Non-finalizer refused by object_data");
        }
        check(md_tok(td(t_explicit_after_newslot)) == (0x06000000u | m_explicit_after_newslot),
              "Explicit override past ancestor newslot");

        const auto abs_t = td(t_abs_fin);
        check(md_tok(abs_t) == (0x06000000u | m_abs_fin) &&
              layouts.instance_shape(abs_t).is_abstract() &&
              layouts.instance_shape(abs_t).requires_lifetime(),
              "Abstract re-abstracted finalizer");
        reject(Error::Unsupported, [&] { layouts.finalizable_object_data(abs_t); });
        const auto conc_t = td(t_concrete_after_abs);
        check(md_tok(conc_t) == (0x06000000u | m_concrete_after_abs) &&
              layouts.finalizable_object_data(conc_t).finalizer != 0,
              "Concrete subclass of abstract finalizer");
    }

    // Negative suite: every malformed override must fail with Error::BadImage.
    const auto expect_bad = [&](const char* label, auto configure) {
        SynthPe pe(core);
        const Id target_rid = configure(pe);
        const auto image_bytes = pe.build();
        const CliImage image(bytes(image_bytes));
        const BindingScope scope({&image, &core.image(), &runtime.image(), &collections.image()},
                                 {&core, &runtime, &collections});
        InstantiationTable types(scope);
        LayoutTable layouts(types);
        const auto target = types.bind_type_in(types.module_type(0), 0x02000000u | target_rid);
        try {
            (void)layouts.finalizer_method(target);
        } catch (const Failure& failure) {
            if (failure.code == Error::BadImage) {
                return;
            }
            throw std::runtime_error(std::string("Wrong failure code for ") + label + ": " + failure.reason);
        }
        throw std::runtime_error(std::string("Malformed finalizer accepted: ") + label);
    };

    expect_bad("OverrideFinalImplicit", [&](SynthPe& pe) {
        const Id base = pe.begin_type("FinalBase", pub_cls, SynthPe::extends_ref(pe.obj_ref));
        pe.add_method("Finalize", fam_virt_fin, {0x20, 0x00, 0x01});
        const Id child = pe.begin_type("Child", pub_cls, SynthPe::extends_def(base));
        pe.add_method("Finalize", fam_virt, {0x20, 0x00, 0x01});
        return child;
    });
    expect_bad("OverrideFinalExplicit", [&](SynthPe& pe) {
        const Id base = pe.begin_type("FinalBase", pub_cls, SynthPe::extends_ref(pe.obj_ref));
        pe.add_method("Finalize", fam_virt_fin, {0x20, 0x00, 0x01});
        const Id child = pe.begin_type("Child", pub_cls, SynthPe::extends_def(base));
        const Id m = pe.add_method("Clean", priv_virt_new, {0x20, 0x00, 0x01});
        pe.add_method_impl(child, SynthPe::coded_def(m), SynthPe::coded_ref(pe.obj_finalize_ref));
        return child;
    });
    expect_bad("DuplicateMethodImpl", [&](SynthPe& pe) {
        const Id cls = pe.begin_type("DupImpl", pub_cls, SynthPe::extends_ref(pe.obj_ref));
        const Id m1 = pe.add_method("Clean1", priv_virt_new, {0x20, 0x00, 0x01});
        const Id m2 = pe.add_method("Clean2", priv_virt_new, {0x20, 0x00, 0x01});
        pe.add_method_impl(cls, SynthPe::coded_def(m1), SynthPe::coded_ref(pe.obj_finalize_ref));
        pe.add_method_impl(cls, SynthPe::coded_def(m2), SynthPe::coded_ref(pe.obj_finalize_ref));
        return cls;
    });
    expect_bad("NonVirtualMethodImplBody", [&](SynthPe& pe) {
        const Id cls = pe.begin_type("NonVirtBody", pub_cls, SynthPe::extends_ref(pe.obj_ref));
        const Id m = pe.add_method("Clean", pub_inst, {0x20, 0x00, 0x01});
        pe.add_method_impl(cls, SynthPe::coded_def(m), SynthPe::coded_ref(pe.obj_finalize_ref));
        return cls;
    });
    expect_bad("StaticMethodImplBody", [&](SynthPe& pe) {
        const Id cls = pe.begin_type("StaticBody", pub_cls, SynthPe::extends_ref(pe.obj_ref));
        const Id m = pe.add_method("Clean", 0x0056u, {0x00, 0x00, 0x01});
        pe.add_method_impl(cls, SynthPe::coded_def(m), SynthPe::coded_ref(pe.obj_finalize_ref));
        return cls;
    });
    expect_bad("WrongSigMethodImplBody", [&](SynthPe& pe) {
        const Id cls = pe.begin_type("WrongSigBody", pub_cls, SynthPe::extends_ref(pe.obj_ref));
        const Id m = pe.add_method("Clean", priv_virt_new, {0x20, 0x01, 0x01, 0x08});
        pe.add_method_impl(cls, SynthPe::coded_def(m), SynthPe::coded_ref(pe.obj_finalize_ref));
        return cls;
    });
    expect_bad("ForeignOwnerMethodImplBody", [&](SynthPe& pe) {
        const Id other = pe.begin_type("Other", pub_cls, SynthPe::extends_ref(pe.obj_ref));
        const Id foreign = pe.add_method("Clean", pub_virt_new, {0x20, 0x00, 0x01});
        const Id cls = pe.begin_type("BadOwner", pub_cls, SynthPe::extends_ref(pe.obj_ref));
        pe.add_method_impl(cls, SynthPe::coded_def(foreign), SynthPe::coded_ref(pe.obj_finalize_ref));
        (void)other;
        return cls;
    });
    expect_bad("PInvokeMethodImplBody", [&](SynthPe& pe) {
        const Id cls = pe.begin_type("PInvokeBody", pub_cls, SynthPe::extends_ref(pe.obj_ref));
        const Id m = pe.add_method("Clean", pinvoke_virt, {0x20, 0x00, 0x01}, 0);
        pe.add_method_impl(cls, SynthPe::coded_def(m), SynthPe::coded_ref(pe.obj_finalize_ref));
        return cls;
    });
    expect_bad("PInvokeImplicitFinalize", [&](SynthPe& pe) {
        const Id cls = pe.begin_type("PInvokeImplicit", pub_cls, SynthPe::extends_ref(pe.obj_ref));
        pe.add_method("Finalize", pinvoke_virt, {0x20, 0x00, 0x01}, 0);
        return cls;
    });
    expect_bad("ConcreteAbstractOwn", [&](SynthPe& pe) {
        const Id cls = pe.begin_type("ConcreteAbs", pub_cls, SynthPe::extends_ref(pe.obj_ref));
        pe.add_method("Finalize", fam_virt_abs, {0x20, 0x00, 0x01}, 0);
        return cls;
    });
    expect_bad("ConcreteAbstractInherited", [&](SynthPe& pe) {
        const Id abs = pe.begin_type("AbsBase", pub_abs, SynthPe::extends_ref(pe.obj_ref));
        pe.add_method("Finalize", fam_virt_abs, {0x20, 0x00, 0x01}, 0);
        const Id child = pe.begin_type("ConcreteChild", pub_cls, SynthPe::extends_def(abs));
        return child;
    });
    expect_bad("DuplicateFinalizeMethodDef", [&](SynthPe& pe) {
        const Id cls = pe.begin_type("DupFinDef", pub_cls, SynthPe::extends_ref(pe.obj_ref));
        pe.add_method("Finalize", fam_virt, {0x20, 0x00, 0x01});
        pe.add_method("Finalize", fam_virt, {0x20, 0x00, 0x01});
        return cls;
    });
    expect_bad("ConflictingImplicitAndExplicit", [&](SynthPe& pe) {
        const Id cls = pe.begin_type("Conflict", pub_cls, SynthPe::extends_ref(pe.obj_ref));
        pe.add_method("Finalize", fam_virt, {0x20, 0x00, 0x01});
        const Id m = pe.add_method("OtherClean", priv_virt_new, {0x20, 0x00, 0x01});
        pe.add_method_impl(cls, SynthPe::coded_def(m), SynthPe::coded_ref(pe.obj_finalize_ref));
        return cls;
    });
    expect_bad("PrivateImplicitFinalize", [&](SynthPe& pe) {
        const Id cls = pe.begin_type("PrivImplicit", pub_cls, SynthPe::extends_ref(pe.obj_ref));
        pe.add_method("Finalize", priv_reuse, {0x20, 0x00, 0x01});
        return cls;
    });
    expect_bad("FieldSigMethodImplDecl", [&](SynthPe& pe) {
        const Id cls = pe.begin_type("FieldDecl", pub_cls, SynthPe::extends_ref(pe.obj_ref));
        const Id m = pe.add_method("Clean", priv_virt_new, {0x20, 0x00, 0x01});
        const Id field_ref = pe.add_member_ref((pe.obj_ref << 3) | 1u, "Finalize", {0x06, 0x08});
        pe.add_method_impl(cls, SynthPe::coded_def(m), SynthPe::coded_ref(field_ref));
        return cls;
    });
}

void check_target_4_8(const BindingScope& scope) {
    InstantiationTable types(scope);
    reject(Error::Unsupported, [&] { LayoutTable bad(types, {4, 4}); });
    reject(Error::Unsupported, [&] { LayoutTable bad(types, {2, 8}); });
    reject(Error::Unsupported, [&] { LayoutTable bad(types, {8, 4}); });
    reject(Error::Unsupported, [&] { LayoutTable bad(types, {0, 0}); });

    LayoutTable layouts(types, {4, 8});
    const auto& cases = scope.image(0);
    const auto token = cases.resolve_i32("Nova.Tests.KernelCases", "Interior", "i32(i32)");
    const auto entry = types.entry({0, token});
    const auto cell = types.bind_type(entry, operand(cases, token, 1, 0x8d));
    const auto field = types.bind_field(entry, operand(cases, token, 0x19, 0x7d));
    const auto id = types.bind_field(entry, operand(cases, token, 0x14, 0x7d));
    const auto node = types.field(field).value;

    const auto& value = layouts.storage(cell);
    check(value.target().pointer_bytes == 4 && value.target().align64_bytes == 8, "32-bit target tag");
    check(value.kind() == StorageKind::Value && value.size_bytes() == 4 && value.alignment_bytes() == 4 &&
          value.reference_offsets() == Offsets{0} && value.array_bytes(2, 8) == 8 &&
          layouts.field_offset(field) == 0, "32-bit Cell<Node> layout");
    const auto& data = layouts.object_data(node);
    check(layouts.storage(node).size_bytes() == 4 && data.size_bytes() == 4 &&
          data.reference_offsets().empty() && layouts.field_offset(id) == 0, "32-bit Node layout");
    const auto& string = layouts.object_data(types.primitive(0x0e));
    check(string.size_bytes() == 6 && string.field_offsets() == Offsets{0, 4}, "32-bit String prefix");

    const auto sr = types.core_type("SR");
    for (Id n = 3; n <= 4; ++n) {
        const auto buffer = types.locals(types.declared_method(sr, 0x06001f55 + n)).at(0);
        const auto& layout = layouts.storage(buffer);
        check(layouts.inline_count(buffer, types.primitive(0x1c)) == n && layout.size_bytes() == n * 4 &&
              layout.reference_offsets().size() == n && layout.reference_offsets().back() == 4 * (n - 1),
              "32-bit inline reference buffer");
    }

    const auto& overflow = layouts.object_data(types.core_type("OverflowException"));
    check(overflow.reference_offsets() == Offsets{0, 4, 8, 12, 16, 20, 24, 28, 32, 36},
          "32-bit inherited exception reference map");

    const auto fill = cases.resolve_i32("Nova.Tests.KernelCases", "Fill", "i32(i32)");
    const auto array_fill = types.bind_method(types.entry({0, fill}), operand(cases, fill, 0x28, 0x28));
    const auto span = types.locals(array_fill).at(1);
    const auto& span_stack = layouts.stack(span);
    check(span_stack.layout.size_bytes() == 8 && span_stack.borrow_offsets == Offsets{0} &&
          span_stack.layout.field_offsets() == Offsets{0, 4}, "32-bit Span<T> layout");

    const auto& typed_ref = layouts.stack(types.primitive(0x16));
    check(typed_ref.layout.size_bytes() == 8 && typed_ref.borrow_offsets == Offsets{0},
          "32-bit TypedReference layout");

    // Nullable<int> (max alignment 4) works on {4, 8}; Explicit/Sequential structs
    // with 8-byte fields preserve 8-byte alignment on {4, 8}.
    const auto core_index = scope.core_library().value();
    const auto core_module = types.module_type(core_index);
    const auto core_caller = types.declared_method(types.primitive(0x1c), 0x060006eeu);
    const auto nullable_open = types.bind_type_token(
        core_caller, scope.find_type(core_index, "System", "Nullable`1").token);
    const auto nullable_i32 = types.construct_unary(nullable_open, types.primitive(0x08));
    const auto nullable_i64 = types.construct_unary(nullable_open, types.primitive(0x0a));
    const auto n32 = layouts.nullable(nullable_i32);
    const auto n64 = layouts.nullable(nullable_i64);
    check(n32.has_value() && n32->has_value_offset == 0 && n32->value_offset == 4 &&
          layouts.storage(nullable_i32).size_bytes() == 8, "32-bit Nullable<int> layout");
    check(n64.has_value() && n64->has_value_offset == 0 && n64->value_offset == 8 &&
          layouts.storage(nullable_i64).size_bytes() == 16 &&
          layouts.storage(nullable_i64).alignment_bytes() == 8, "32-bit Nullable<long> layout");

    const auto dec = types.core_type("Decimal");
    check(layouts.storage(dec).size_bytes() == 16 && layouts.storage(dec).alignment_bytes() == 8,
          "32-bit Decimal explicit 8-byte alignment");
    const auto guid = types.bind_type_in(core_module, scope.find_type(core_index, "System", "Guid").token);
    check(layouts.storage(guid).size_bytes() == 16 && layouts.storage(guid).alignment_bytes() == 4,
          "32-bit Guid sequential layout");

    // Auto-layout aggregates containing 8-byte fields (e.g. DateTime) stay
    // unsupported on {4, 8} per managed_layout.cpp.
    const auto dt = types.bind_type_in(core_module, scope.find_type(core_index, "System", "DateTime").token);
    reject(Error::Unsupported, [&] { (void)layouts.storage(dt); });

    // ADR-0033: Vector64<T> (8B/align 8) and Vector128<T> (16B/align 16) are
    // supported on {4, 8} across all 12 IsSupported primitive element types,
    // matching .NET 10.0.14 x86 and x64 layouts identically.
    const auto vec = [&](const char* name, TypeId arg) {
        const auto def = scope.find_type(core_index, "System.Runtime.Intrinsics", name);
        check(def.token != 0, "Missing CoreLib vector definition");
        return types.construct_unary(types.bind_type_token(core_caller, def.token), arg);
    };
    for (const std::uint8_t elem : {std::uint8_t{0x04}, std::uint8_t{0x05}, std::uint8_t{0x06},
                                    std::uint8_t{0x07}, std::uint8_t{0x08}, std::uint8_t{0x09},
                                    std::uint8_t{0x0a}, std::uint8_t{0x0b}, std::uint8_t{0x0c},
                                    std::uint8_t{0x0d}, std::uint8_t{0x18}, std::uint8_t{0x19}}) {
        const auto t = types.primitive(elem);
        const auto& v64 = layouts.storage(vec("Vector64`1", t));
        check(v64.kind() == StorageKind::Value && v64.rule() == LayoutRule::Sequential &&
              v64.size_bytes() == 8 && v64.alignment_bytes() == 8 &&
              v64.field_offsets() == Offsets{0} && v64.reference_offsets().empty() &&
              v64.fully_covered(), "32-bit Vector64<T> layout");
        const auto& v128 = layouts.storage(vec("Vector128`1", t));
        check(v128.kind() == StorageKind::Value && v128.rule() == LayoutRule::Sequential &&
              v128.size_bytes() == 16 && v128.alignment_bytes() == 16 &&
              v128.field_offsets() == Offsets{0, 8} && v128.reference_offsets().empty() &&
              v128.fully_covered(), "32-bit Vector128<T> layout");
    }

    // Nullable<Vector64<int>> and Nullable<Vector128<int>> on {4, 8}.
    const auto v64_i32 = vec("Vector64`1", types.primitive(0x08));
    const auto v128_i32 = vec("Vector128`1", types.primitive(0x08));
    const auto nv64 = layouts.nullable(types.construct_unary(nullable_open, v64_i32));
    const auto nv128 = layouts.nullable(types.construct_unary(nullable_open, v128_i32));
    check(nv64.has_value() && nv64->has_value_offset == 0 && nv64->value_offset == 8 &&
          layouts.storage(types.construct_unary(nullable_open, v64_i32)).size_bytes() == 16 &&
          layouts.storage(types.construct_unary(nullable_open, v64_i32)).alignment_bytes() == 8,
          "32-bit Nullable<Vector64<int>> layout");
    check(nv128.has_value() && nv128->has_value_offset == 0 && nv128->value_offset == 16 &&
          layouts.storage(types.construct_unary(nullable_open, v128_i32)).size_bytes() == 32 &&
          layouts.storage(types.construct_unary(nullable_open, v128_i32)).alignment_bytes() == 16,
          "32-bit Nullable<Vector128<int>> layout");

    // System.Numerics fixed structs on {4, 8}.
    for (const auto& [name, expected_size] : {
             std::pair{"Vector2", 8u}, std::pair{"Vector3", 12u}, std::pair{"Vector4", 16u},
             std::pair{"Quaternion", 16u}, std::pair{"Plane", 16u},
             std::pair{"Matrix3x2", 24u}, std::pair{"Matrix4x4", 64u}}) {
        const auto def = scope.find_type(core_index, "System.Numerics", name);
        check(def.token != 0, "Missing System.Numerics type");
        const auto& layout = layouts.storage(types.bind_type_in(core_module, def.token));
        check(layout.kind() == StorageKind::Value && layout.rule() == LayoutRule::Sequential &&
              layout.size_bytes() == expected_size && layout.alignment_bytes() == 4 &&
              layout.reference_offsets().empty() && layout.fully_covered(),
              "32-bit System.Numerics layout");
    }

    // Vector256/Vector512 stay rejected on {4, 8}; unsupported element types stay
    // rejected for Vector64/Vector128 on both {4, 8} and {8, 8}.
    reject(Error::Unsupported, [&] { (void)layouts.storage(vec("Vector256`1", types.primitive(0x08))); });
    reject(Error::Unsupported, [&] { (void)layouts.storage(vec("Vector512`1", types.primitive(0x08))); });
    const auto day_of_week = types.bind_type_in(core_module, scope.find_type(core_index, "System", "DayOfWeek").token);
    const auto span_open = types.bind_type_token(
        core_caller, scope.find_type(core_index, "System", "Span`1").token);
    const auto span_i32 = types.construct_unary(span_open, types.primitive(0x08));
    LayoutTable layouts_x64(types, {8, 8});
    for (const char* name : {"Vector64`1", "Vector128`1"}) {
        for (const TypeId bad_elem : {types.primitive(0x02), types.primitive(0x03),
                                      types.primitive(0x0e), types.primitive(0x1c),
                                      dec, guid, day_of_week, span_i32}) {
            const auto bad_vec = vec(name, bad_elem);
            reject(Error::Unsupported, [&] { (void)layouts.storage(bad_vec); });
            reject(Error::Unsupported, [&] { (void)layouts_x64.storage(bad_vec); });
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 3 || argc == 4, "Expected KernelCases.dll framework-directory [Novel.dll]");
        const std::filesystem::path fx(argv[2]);
        const FrameworkInput core(bytes(read(fx / "System.Private.CoreLib.dll")), "win-x64", FrameworkRole::CoreLib);
        const FrameworkInput runtime(bytes(read(fx / "System.Runtime.dll")), "win-x64", FrameworkRole::Runtime);
        const FrameworkInput collections(bytes(read(fx / "System.Collections.dll")), "win-x64", FrameworkRole::Collections);
        const CliImage cases(bytes(read(argv[1])));
        const BindingScope scope({&cases, &core.image(), &runtime.image(), &collections.image()},
                                 {&core, &runtime, &collections});
        check_cases(scope);
        check_target_4_8(scope);
        check_vectors(scope);
        check_corelib_finalizers(scope);
        check_synthetic_finalizers(core, runtime, collections);
        if (argc == 4) {
            const auto input = read(argv[3]);
            check_bad_explicit(input, core, runtime, collections);
            const CliImage novel(bytes(input));
            const BindingScope extra({&novel, &core.image(), &runtime.image(), &collections.image()},
                                     {&core, &runtime, &collections});
            check_novel(extra);
            std::puts("Independent nested layouts OK");
        }
        std::puts("Metadata layouts OK: Interior, Array.Fill span, List<T>, Enumerator, Vector64/128/256/512, Finalizers");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "Layout failure: %s at 0x%08x\n", failure.reason, failure.token);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
    }
    return 1;
}
