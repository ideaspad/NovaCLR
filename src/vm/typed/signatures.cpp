#include "vm/typed/async_closed.h"
#include "vm/typed/mixed_tuple.h"
#include "vm/typed/linked_time_comparer.h"
#include "vm/typed/boxed_address.h"
#include "vm/typed/list_interface.h"
#include "vm/typed/set_interface.h"
#include "vm/typed/pair_collection.h"
#include "vm/typed/linked_linked_list.h"
#include "vm/typed/generic_virtual.h"
#include "vm/typed/indirect.h"
#include "vm/typed/closed_integer_borrow.h"
#include "vm/typed/basic_runtime.h"
#include "vm/typed/generic.h"
#include "vm/typed/span_element.h"
#include "vm/typed/generic_matrix.h"
#include "vm/typed/generic_field.h"
#include "vm/typed/remote_static.h"
#include "vm/typed/array_handle.h"
#include "vm/typed/array_bind.h"
#include "vm/typed/array_identity.h"
#include "vm/typed/dynamic_variance.h"
#include "vm/typed/imported_instance.h"
#include "vm/typed/imported_derived.h"
#include "vm/typed/imported_nested.h"
#include "vm/typed/calendar_types.h"
#include "vm/typed/grouping.h"
#include "vm/typed/zone_shape.h"
#include "vm/typed/strings.h"
#include "vm/typed/socket_projection.h"
#include "vm/typed/struct_field_borrow.h"

#include "vm/typed/root_bind.h"
#include "bcl/net10/corelib.h"
#include "metadata/generic_constraints.h"
#include "metadata/type_spec.h"
#include "vm/typed/assembly_context.h"
#include "vm/typed/bit_collections.h"
#include "vm/typed/member_query.h"
#include "vm/typed/async_bind.h"
#include "vm/typed/isa_shape.h"
#include "vm/typed/buffer_owner.h"
#include "vm/typed/byte_sequence.h"
#include "vm/typed/component_convert.h"
#include "vm/typed/masked_text.h"
#include "vm/typed/legacy_map.h"
#include "vm/typed/design_command.h"
#include "vm/typed/claims.h"
#include "vm/typed/design_services.h"
#include "vm/typed/interop_wrapper.h"
#include "vm/typed/annotation_bind.h"
#include "vm/typed/access_bind.h"
#include "vm/typed/certificate_bind.h"
#include "vm/typed/emit_opcode.h"
#include "vm/typed/symbol_bind.h"
#include "vm/typed/metadata_handle.h"
#include "vm/typed/async_machine.h"
#include "vm/typed/attribute_bind.h"
#include "vm/typed/io_record.h"
#include "vm/typed/ambient.h"
#include "vm/typed/json_bind.h"
#include "vm/typed/data_container.h"
#include "vm/typed/db_common.h"
#include "vm/typed/sync_primitive.h"
#include "vm/typed/linked_lazy.h"
#include "vm/typed/network_option.h"
#include "vm/typed/service_option.h"
#include "vm/typed/xml_value.h"
#include "vm/typed/managed_stack.h"
#include "vm/typed/process_start.h"
#include "vm/typed/color_value.h"
#include "vm/typed/complex_bind.h"
#include "vm/typed/sql_instance.h"
#include "vm/typed/trace_value.h"
#include "vm/typed/total_order.h"
#include "vm/typed/wide_members.h"
#include "vm/typed/big_integer_bind.h"
#include "vm/typed/json_document_bind.h"
#include "vm/typed/json_node_bind.h"
#include "vm/typed/json_stream_bind.h"
#include "vm/typed/geometry.h"
#include "vm/typed/interop_record.h"
#include "vm/typed/geometry_pair.h"
#include "vm/typed/composite.h"
#include "vm/typed/custom_exception.h"
#include "vm/typed/delegate_bind.h"
#include "vm/typed/runtime_cleanup.h"
#include "vm/typed/dynamic_bind.h"
#include "vm/typed/queryable.h"
#include "vm/typed/enum_array.h"
#include "vm/typed/enum_bind.h"
#include "vm/typed/literal_catalog.h"
#include "vm/typed/linked_linq_setops.h"
#include "vm/typed/list_value.h"
#include "vm/typed/linked_priority_queue.h"
#include "vm/typed/int_map.h"
#include "vm/typed/linked_kvp.h"
#include "vm/typed/memory_manager.h"
#include "vm/typed/handle_lifetime.h"
#include "vm/typed/nfloat.h"
#include "vm/typed/observer.h"
#include "vm/typed/regex_types.h"
#include "vm/typed/global_text.h"
#include "vm/typed/web_encoder.h"
#include "vm/typed/rune.h"
#include "vm/typed/task_span.h"
#include "vm/typed/throw_bind.h"
#include "vm/typed/type_attributes.h"
#include "vm/typed/user_inline_array.h"

#include <string_view>

namespace novaclr::vm::typed {
namespace {

using Element = metadata::ElementType;
using metadata::FileRange;
using metadata::ParseError;
constexpr uint32_t rid_mask = 0x00ffffff;
constexpr uint32_t slot_limit = 4096;
constexpr Type native_integer{sizeof(void*) == 4 ? Kind::I32 : Kind::I64};

[[noreturn]] void unsupported(size_t offset, const char* reason) {
    throw ParseError{5, offset, reason};
}

bool runtime(const Module& module, uint32_t token, std::string_view name,
             std::string_view ns = "System") {
    return token >> 24 == 1 &&
           bcl::net10::is_runtime_ref(module.tables, token & rid_mask, module.image.bytes, ns, name);
}

constexpr std::string_view memory_identity =
    "System.Memory, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";

bool assembly_element(const Module& module, uint32_t token) {
    return token >> 24 == 1 && (loader_context_ref(module, token & rid_mask) ||
           runtime(module, token, "Assembly", "System.Reflection"));
}

bool stopwatch_type_ref(const Module& module, uint32_t token) {
    if ((token >> 24) != 1) return false;
    if (runtime(module, token, "Stopwatch", "System.Diagnostics")) return true;
    const uint32_t row = token & rid_mask;
    return assembly_type_ref(module, row, "Stopwatch", "System.Diagnostics",
                             "System.Runtime.Extensions, Version=10.0.0.0, Culture=neutral, "
                             "PublicKeyToken=b03f5f7f11d50a3a, Flags=0") ||
           assembly_type_ref(module, row, "Stopwatch", "System.Diagnostics",
                             "System.Private.CoreLib, Version=10.0.0.0, Culture=neutral, "
                             "PublicKeyToken=7cec85d7bea7798e, Flags=0");
}

Type framework(const Module& module, uint32_t token) {
    const auto& tables = module.tables;
    const uint32_t row = token & rid_mask;
    const auto name = tables.string(tables.get(1, row, 1));
    if (exception_base(module, token)) return {Kind::Exception, token};
    if (const auto mask = masked_text::reference(module, row); mask.kind != Kind::Void) return mask;
    if (const auto converter = component_convert::reference(module, row); converter.kind != Kind::Void)
        return converter;
    if (name == "Collection" && basic_runtime::collection_ref(module, row)) return {Kind::VbCollection};
    if (name == "ErrObject" && basic_runtime::error_ref(module, row)) return {Kind::BasicError};
    if (name == "CommandID" && design::reference(module, row, name)) return {Kind::DesignCommand};
    if (const auto w = wrapper::type(module, row); w.kind != Kind::Void) return w;
    if (name == "OpCode" && emit::reference(module, row, name)) return {Kind::EmitCode};
    if (regex_bcl::evaluator(module, row)) return {Kind::Delegate, token};
    if (const auto type = symbols::projected(module, row); type.kind != Kind::Void) return type;
    if (const auto type = metadata_handle::projected(module, row); type.kind != Kind::Void) return type;
    if (!runtime_cleanup::name(module, token).empty()) return {Kind::Delegate, token};
    if (attribute_type(module, token)) return {Kind::Attribute, token};
    const auto context = assembly_context_type(module, token);
    if (context.kind != Kind::Void) return context;
    const auto component = component_event_type(module, token);
    if (component.kind != Kind::Void) return component;
    if (dynamic_detail::named(module, token, "DynamicObject")) return {Kind::Object, token};
    const auto dynamic = dynamic_type(module, token);
    if (dynamic.kind != Kind::Void) return dynamic;
    if (dynamic_detail::named(module, token, "IQueryable", "System.Linq")) return queryable::untyped;
    if (runtime(module, token, "CompositeFormat", "System.Text")) return {Kind::CompositeFormat};
    if (const auto value = regex_bcl::value_type(module, row); value.kind != Kind::Void) return value;
    if (const auto type = regex_bcl::owner(module, row); type != regex_bcl::Options)
        return {Kind::RegexReference, type};
    if (runtime(module, token, "Calendar", "System.Globalization")) return {Kind::CalendarReference};
    if (runtime(module, token, "DateTimeFormatInfo", "System.Globalization")) return {Kind::DateFormatInfo};
    if (runtime(module, token, "TimeZoneInfo")) return {Kind::DateZoneInfo};
    if (const auto zone = nested_zone_type(module, row); zone != Kind::Void) return {zone};
    if (runtime(module, token, "DaylightTime", "System.Globalization")) return {Kind::LegacyDaylight};
    if (runtime(module, token, "TimeZone")) return {Kind::LegacyZone};
    for (uint32_t kind = calendars::Gregorian; kind < calendars::Count; ++kind) {
        if (name == calendars::names[kind] && runtime(module, token, name, "System.Globalization"))
            return {Kind::CalendarReference, kind};
    }
    if (runtime(module, token, "CompareInfo", "System.Globalization")) return {Kind::CompareInfo};
    if (runtime(module, token, "SafeSerializationEventArgs", "System.Runtime.Serialization")) {
        return {Kind::SafeSerializationEvent};
    }
    if (runtime(module, token, "SerializationInfoEnumerator", "System.Runtime.Serialization"))
        return {Kind::SerializationInfo, 1};
    if (runtime(module, token, "SerializationInfo", "System.Runtime.Serialization")) return {Kind::SerializationInfo};
    if (runtime(module, token, "StreamingContext", "System.Runtime.Serialization")) return {Kind::StreamingContext};
    if (runtime(module, token, "IFormatterConverter", "System.Runtime.Serialization")) return {Kind::FormatterConverter, 1};
    if (assembly_type_ref(module, row, "FormatterConverter", "System.Runtime.Serialization",
                          "System.Runtime.Serialization.Formatters, Version=8.1.0.0, Culture=neutral, "
                          "PublicKeyToken=b03f5f7f11d50a3a, Flags=0")) {
        return {Kind::FormatterConverter};
    }
    if (runtime(module, token, "CultureInfo", "System.Globalization")) return {Kind::InvariantCulture};
    if (runtime(module, token, "NumberFormatInfo", "System.Globalization")) return invariant_number_info;
    if (runtime(module, token, "TextInfo", "System.Globalization")) return invariant_text_info;
    if (runtime(module, token, "StringRuneEnumerator", "System.Text")) return {Kind::StringRuneEnumerator};
    if (assembly_type_ref(module, row, "SpanRuneEnumerator", "System.Text", memory_identity)) {
        return {Kind::SpanRuneEnumerator};
    }
    if (assembly_type_ref(module, row, "SpanLineEnumerator", "System.Text", memory_identity)) {
        return {Kind::SpanLineEnumerator};
    }
    if (runtime(module, token, "IPinnable", "System.Buffers")) return pinnable_type;
    if (runtime(module, token, "MemoryHandle", "System.Buffers")) return {Kind::MemoryHandle};
    if (runtime(module, token, "GCMemoryInfo")) return {Kind::MemoryReport};
    if (runtime(module, token, "GCGenerationInfo")) return {Kind::GenerationRecord};
    if (runtime(module, token, "GCHandle", "System.Runtime.InteropServices")) return {Kind::GCHandle};
    if (byte_sequence::owner(module, token) == byte_sequence::position) return byte_sequence::position;
    if (runtime(module, token, "WeakReference")) return root_bind::untyped;
    if (runtime(module, token, "DependentHandle", "System.Runtime")) return root_bind::dependent;
    if (runtime(module, token, "ModuleHandle")) return {Kind::ModuleHandle};
    if (runtime(module, token, "RuntimeMethodHandle")) return {Kind::MethodHandle};
    if (runtime(module, token, "Module", "System.Reflection")) return {Kind::RuntimeModule};
    if (token >> 24 == 1 && nfloat_ref(module, row)) return {Kind::NFloatBits};
    if (runtime(module, token, "IStrongBox", "System.Runtime.CompilerServices")) return {Kind::StrongBox};
    if (runtime(module, token, "PermissionSet", "System.Security")) return {Kind::AppDomain, token};
    if (runtime(module, token, "ITuple", "System.Runtime.CompilerServices")) return {Kind::ITuple};
    if (runtime(module, token, "IEnumerator", "System.Collections")) return {Kind::ArrayEnumerator};
    if (const auto bits = bit_collection_kind(module, token); bits != Kind::Void) return {bits};
    if (runtime(module, token, "ArrayList", "System.Collections")) return {Kind::LegacyList};
    if (const auto map = legacy_map_type(module, token); map.kind != Kind::Void) return map;
    if (runtime(module, token, "IList", "System.Collections")) return {Kind::LegacyView};
    if (runtime(module, token, "ICollection", "System.Collections")) return {Kind::LegacyCollection};
    if (runtime(module, token, "MethodInfo", "System.Reflection")) return {Kind::MethodInfo};
    if (runtime(module, token, "TypeInfo", "System.Reflection")) return {Kind::RuntimeType};
    if (runtime(module, token, "PropertyInfo", "System.Reflection")) return member_query::property;
    if (runtime(module, token, "ParameterInfo", "System.Reflection")) return member_query::parameter_info;
    if (runtime(module, token, "EventInfo", "System.Reflection")) return member_query::event;
    if (runtime(module, token, "ConstructorInfo", "System.Reflection")) return member_query::ctor;
    if (runtime(module, token, "IDictionary", "System.Collections")) return {Kind::ExceptionData};
    if (runtime(module, token, "MethodBase", "System.Reflection")) return {Kind::ExceptionMethod};
    if (wrapper_kind(module, token) != WrapperKind::None) return {Kind::Object, token};
    if (handle_base(module, token) != HandleBase::None) return {Kind::Object, token};
    if (trace_listener_type(module, token)) return {Kind::Object, token};
    if (const auto io = io_record::identity(module, row)) return {Kind::IoRecord, io};
    if (const auto json = json_write::identity(module, row); json.kind != Kind::Void) return json;
    if (const auto item = relational::identity(module, row)) return {Kind::DataContainer, item};
    if (const auto item = db_common::identity(module, row)) return {Kind::DbCommon, item};
    if (const auto sync = sync_primitive::identity(module, row)) return {Kind::SyncPrimitive, sync};
    if (sync_primitive::cookie_type(module, row)) return {Kind::LockCookie};
    if (sync_primitive::scope_type(module, row)) return {Kind::LockScope};
    if (sync_primitive::options_type(module, row)) return {Kind::WaitOptions};
    if (const auto spin = sync_primitive::spin_type(module, row)) return {Kind::SpinValue, spin};
    if (const auto net = network_option::identity(module, row)) return {Kind::IoRecord, net};
    if (const auto service = service_option::identity(module, row)) return {Kind::IoRecord, service};
    if (const auto dom = json_dom::identity(module, row); dom.kind != Kind::Void) return dom;
    if (const auto tree = json_tree::identity(module, row); tree.kind != Kind::Void) return tree;
    if (json_dom::named(module, row, "JsonNamingPolicy")) return {Kind::JsonNaming};
    if (const auto scan = json_scan::identity(module, row); scan.kind != Kind::Void) return scan;
    if (const auto xml = xml_settings_type(module, row); xml.kind != Kind::Void) return xml;
    if (activity_tags::is_collection(module, row)) return activity_tags::collection;
    if (const auto buffer = sql::buffer_type(module, row); buffer.kind != Kind::Void) return buffer;
    if (const auto stack = managed_stack::owner(module, row); stack.kind != Kind::Void) return stack;
    if (process_start::is_info(module, row)) return {Kind::ProcessStartInfo};
    if (const auto claim = claims::type(module, row); claim.kind != Kind::Void) return claim;
    if (const auto model = component_model::local(module, row); model.kind != Kind::Void) return model;
    if (annotations::reference(module, row, "ValidationContext")) return annotations::context;
    if (annotations::reference(module, row, "ValidationResult")) return annotations::result;
    if (const auto value = access_model::local(module, row); value.kind != Kind::Void) return value;
    if (const auto value = cert_data::local(module, row); value.kind != Kind::Void) return value;
    if (process_start::is_process(module, row)) return process_start::detached_process;
    if (const auto projected = diagnostics::owner(module, row); projected.kind != Kind::Void) return projected;
    if (assembly_type_ref(module, row, "TraceListenerCollection", "System.Diagnostics", trace_identity)) {
        return {Kind::TraceListeners};
    }
    if (stopwatch_type_ref(module, token)) return {Kind::Stopwatch};
    if (runtime(module, token, "TimeProvider")) return {Kind::TaskService, 1};
    if (runtime(module, token, "AsyncCallback")) return apm_callback;
    if (runtime(module, token, "TaskScheduler", "System.Threading.Tasks")) return {Kind::TaskService, 2};
    if (runtime(module, token, "ConcurrentExclusiveSchedulerPair", "System.Threading.Tasks"))
        return {Kind::TaskService, 11};
    if (runtime(module, token, "UnobservedTaskExceptionEventArgs", "System.Threading.Tasks"))
        return {Kind::TaskService, 12};
    if (runtime(module, token, "TaskFactory", "System.Threading.Tasks")) return {Kind::TaskService, 3};
    if (runtime(module, token, "Task", "System.Threading.Tasks")) return {Kind::TaskValue};
    if (runtime(module, token, "TaskCompletionSource", "System.Threading.Tasks")) return {Kind::TaskSource, 1};
    const auto builder = async_builder_ref(module, token);
    if (builder.kind == Kind::AsyncBuilder) return builder;
    const auto configured = configured_plain_type(module, token);
    if (configured.kind != Kind::Void) return configured;
    if (runtime(module, token, "ValueTask", "System.Threading.Tasks")) return {Kind::ValueTaskInt, 1};
    if (runtime(module, token, "ValueTaskAwaiter", "System.Runtime.CompilerServices")) return {Kind::TaskAwaiter, 6};
    if (runtime(module, token, "TaskAwaiter", "System.Runtime.CompilerServices")) return {Kind::TaskAwaiter};
    if (runtime(module, token, "Uri") ||
        assembly_type_ref(module, row, "Uri", "System",
                          "System.Private.Uri, Version=10.0.0.0, Culture=neutral, "
                          "PublicKeyToken=b03f5f7f11d50a3a, Flags=0")) return {Kind::Uri};
    if (runtime(module, token, "UriBuilder")) return {Kind::UriBuilder};
    if (runtime(module, token, "Random")) return {Kind::RandomValue};
    constexpr auto primitives =
        "System.Net.Primitives, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    if (assembly_type_ref(module, row, "IPAddress", "System.Net", primitives)) return {Kind::IPAddress};
    if (assembly_type_ref(module, row, "HttpMethod", "System.Net.Http",
                          "System.Net.Http, Version=10.0.0.0, Culture=neutral, "
                          "PublicKeyToken=b03f5f7f11d50a3a, Flags=0")) return {Kind::HttpMethod};
    if (assembly_type_ref(module, row, "EndPoint", "System.Net", primitives)) return {Kind::EndPoint};
    if (assembly_type_ref(module, row, "IPEndPoint", "System.Net", primitives)) return {Kind::IPEndPoint};
    if (assembly_type_ref(module, row, "DnsEndPoint", "System.Net", primitives)) return {Kind::DnsEndPoint};
    if (const auto projected = socket_projection::identity(module, row); projected.kind != Kind::Void) return projected;
    if (complex_number::identity(module, row)) return complex_number::value_type;
    if (const auto t = trace_value::owner(module, row); t.kind != Kind::Void) return t;
    if (big_integer::identity(module, row)) return big_integer::value_type;
    if (const auto g = geometry_type(module, row); g.kind != Kind::Void) return g;
    if (const auto record = interop_record::type(module, row); record.kind != Kind::Void) return record;
    if (assembly_type_ref(module, row, "Color", "System.Drawing", drawing_identity)) return {Kind::ColorValue};
    if (const auto code = sql::identity(module, row)) return {Kind::SqlScalar, code};
    if (assembly_type_ref(module, row, "StandardFormat", "System.Buffers", memory_identity))
        return {Kind::StandardFormat};
    if (assembly_type_ref(module, row, "KnownColor", "System.Drawing", drawing_identity)) return {Kind::I32};
    if (const auto txt = global_text::identity(module, row); txt != Type{}) return txt;
    if (const auto web = web_encoder::identity(module, row); web.kind != Kind::Void) return web;
    if (assembly_type_ref(module, row, "UnicodeRange", "System.Text.Unicode", unicode_range_identity)) {
        return {Kind::UnicodeRange};
    }
    if (runtime(module, token, "Encoder", "System.Text")) return {Kind::TextEncoder};
    if (runtime(module, token, "Decoder", "System.Text")) return {Kind::TextDecoder};
    if ((name == "EncoderFallbackBuffer" || name == "EncoderReplacementFallbackBuffer" ||
         name == "EncoderExceptionFallbackBuffer") && runtime(module, token, name, "System.Text"))
        return {Kind::EncoderBuffer};
    if ((name == "DecoderFallbackBuffer" || name == "DecoderReplacementFallbackBuffer" ||
         name == "DecoderExceptionFallbackBuffer") && runtime(module, token, name, "System.Text"))
        return {Kind::DecoderBuffer};
    if ((name == "EncoderFallback" || name == "EncoderExceptionFallback" || name == "EncoderReplacementFallback") &&
        runtime(module, token, name, "System.Text")) return {Kind::EncoderFallback};
    if ((name == "DecoderFallback" || name == "DecoderExceptionFallback" || name == "DecoderReplacementFallback") &&
        runtime(module, token, name, "System.Text")) return {Kind::DecoderFallback};
    if (runtime(module, token, "Encoding", "System.Text") ||
        ((name == "UTF8Encoding" || name == "UTF32Encoding" || name == "UnicodeEncoding" || name == "ASCIIEncoding") &&
         assembly_type_ref(module, row, name, "System.Text",
            "System.Text.Encoding.Extensions, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0"))) {
        return {Kind::Encoding};
    }
    if (runtime(module, token, "OSPlatform", "System.Runtime.InteropServices")) return {Kind::OSPlatform};
    if (runtime(module, token, "CancellationTokenSource", "System.Threading")) return {Kind::CancelSource};
    if (runtime(module, token, "CancellationToken", "System.Threading")) return {Kind::CancelToken};
    const auto ambient_type = ambient::framework(module, row);
    if (ambient_type.kind != Kind::Void) return ambient_type;
    if (runtime(module, token, "StringBuilder", "System.Text")) return {Kind::Builder};
    if (runtime(module, token, "Rune", "System.Text")) return {Kind::Rune};
    if (runtime(module, token, "HashCode")) return {Kind::HashCode};
    if (runtime(module, token, "FieldInfo", "System.Reflection")) return {Kind::FieldInfo};
    if (runtime(module, token, "DefaultInterpolatedStringHandler", "System.Runtime.CompilerServices")) {
        return {Kind::Interpolated};
    }
    if (name == "TryWriteInterpolatedStringHandler" && tables.string(tables.get(1, row, 2)).empty()) {
        const auto parent = tables.get(1, row, 0);
        if ((parent & 3u) == 3 && assembly_type_ref(module, parent >> 2, "MemoryExtensions", "System",
                                                   memory_identity)) {
            return {Kind::WriteHandler};
        }
    }
    if ((name == "AppendInterpolatedStringHandler" || name == "ChunkEnumerator") &&
        tables.string(tables.get(1, row, 2)).empty()) {
        const auto parent = tables.get(1, row, 0);
        if ((parent & 3u) == 3 && runtime(module, 0x01000000u | (parent >> 2), "StringBuilder", "System.Text")) {
            return {name == "ChunkEnumerator" ? Kind::ChunkEnumerator : Kind::AppendHandler};
        }
    }
    if (runtime(module, token, "ExceptionDispatchInfo", "System.Runtime.ExceptionServices")) {
        return {Kind::ExceptionDispatch};
    }
    if (runtime(module, token, "FrameworkName", "System.Runtime.Versioning")) return {Kind::AppDomain, token};
    if (runtime(module, token, "FirstChanceExceptionEventArgs", "System.Runtime.ExceptionServices")) {
        return {Kind::ExceptionEvent};
    }
    if (name.find('.') == std::string_view::npos && runtime(module, token, name)) {
        if (name == "Object") return {Kind::Object};
        if (name == "Decimal") return {Kind::Decimal};
        if (name == "TimeSpan") return {Kind::TimeSpan};
        if (name == "DateTime") return {Kind::DateTime};
        if (name == "DateTimeOffset") return {Kind::DateTimeOffset};
        if (name == "Guid") return {Kind::GuidValue};
        if (name == "DateOnly") return {Kind::DateOnly};
        if (name == "TimeOnly") return {Kind::TimeOnly};
        if (name == "IDisposable") return subscription;
        if (name == "IAsyncDisposable") return async_disposable;
        if (name == "ICustomFormatter" || name == "ICloneable") return {Kind::Object, token};
        if (name == "Void") return {Kind::VoidType};
        if (name == "AppDomain" || name == "AppDomainSetup" ||
            name == "Version" || name == "OperatingSystem") return {Kind::AppDomain, token};
        if (name == "UnhandledExceptionEventArgs") return {Kind::UnhandledEvent};
        if (name == "IAsyncResult") return {Kind::AsyncResult};
        if (name == "EventHandler" || name == "AssemblyLoadEventHandler" ||
            name == "ResolveEventHandler" || name == "UnhandledExceptionEventHandler") {
            return {Kind::Delegate, token};
        }
        if (name == "Array") return {Kind::SystemArray};
        if (name == "CharEnumerator") return {Kind::CharEnumerator};
        if (name == "Type") return {Kind::RuntimeType};
        if (name == "FormattableString") return {Kind::Formattable};
        if (name == "ArgIterator") return {Kind::ArgIterator};
        if (name == "RuntimeArgumentHandle") return {Kind::ArgumentHandle};
        if (name == "StringComparer") return {Kind::StringComparer};
        if (name == "EventArgs") return {Kind::Object, token};
        if (name == "Int128") return {Kind::Int128Bits};
        if (name == "UInt128") return {Kind::UInt128Bits};
        if (name == "Half") return {Kind::HalfBits};
        if (name == "ValueTuple") return {Kind::ValueTuple};
        if (name == "Index") return {Kind::IndexValue};
        if (name == "Range") return {Kind::RangeValue};
        if (name == "String") return {Kind::String};
        if (name == "Int32") return {Kind::I32};
        if (name == "IntPtr" || name == "UIntPtr") return native_integer;
        if (name == "Int64") return {Kind::I64};
        if (name == "UInt64") return {Kind::U64};
        if (name == "Single") return {Kind::F32};
        if (name == "Double") return {Kind::F64};
        if (name == "RuntimeFieldHandle") return {Kind::FieldHandle};
        if (name == "Action") return {Kind::Delegate, token};
        if (name == "Delegate" || name == "MulticastDelegate") return {Kind::Delegate};
    }
    if (literal_type(module, token)) return {Kind::LiteralOwner, token};
    unsupported(tables.offset(1, row, 0), "unsupported framework type or assembly identity");
}

bool wide_number(Kind kind) {
    return kind == Kind::I64 || kind == Kind::F32 || kind == Kind::F64;
}

uint32_t declaring_type(const Module& module, uint32_t token) {
    const auto owner = module.owners.find(token);
    if (owner == module.owners.end()) throw ParseError{3, 0, "missing declaring type"};
    return owner->second;
}

// IsExternalInit marks the setter return. It has no stack slot and does
// not grant permission to write readonly storage. Require the local
// MethodSemantics association, not a name resembling an accessor.
bool init_setter(const Module& module, uint32_t token) {
    const auto rid = token & rid_mask;
    const auto& method = module.image.methods.at(rid - 1);
    if ((method.flags & 0x810u) != 0x800u || method.calling_convention != 0x20 ||
        !method.parameter_count) return false;

    const auto& tables = module.tables;
    uint32_t property = 0;
    for (uint32_t row = 1; row <= tables.count(24); ++row) {
        if (tables.get(24, row, 1) != rid) continue;
        const auto association = tables.get(24, row, 2);
        if (property || tables.get(24, row, 0) != 1 || !(association & 1u)) return false;
        property = association >> 1;
        if (!property || property > tables.count(23)) return false;
    }
    if (!property) return false;
    const auto owner = declaring_type(module, token) & rid_mask;
    for (uint32_t row = 1; row <= tables.count(21); ++row) {
        if (tables.get(21, row, 0) != owner) continue;
        const auto end = row == tables.count(21) ? tables.count(23) + 1 : tables.get(21, row + 1, 1);
        return tables.get(21, row, 1) <= property && property < end;
    }
    return false;
}

// The original framework bindings specialize a single Int32 parameter.
// Local MethodSpec calls instead supply their checked argument vector.
const std::vector<Type>& single_i32() {
    static const std::vector<Type> arguments{{Kind::I32}};
    return arguments;
}

// Keep the established untagged I4/I8/R4/R8 identities. Other scalars share
// their stack width, but must never share a specialization or static fields.
Type scalar_argument(Element tag) {
    const auto token = static_cast<uint32_t>(tag);
    switch (tag) {
    case Element::Boolean:
    case Element::Char:
    case Element::I1:
    case Element::U1:
    case Element::I2:
    case Element::U2:
    case Element::U4: return {Kind::I32, token};
    case Element::I4: return {Kind::I32};
    case Element::I8: return {Kind::I64};
    case Element::U8: return {Kind::I64, token};
    case Element::R4: return {Kind::F32};
    case Element::R8: return {Kind::F64};
    case Element::NativeInt:
    case Element::NativeUInt: return {native_integer.kind, token};
    default: return {};
    }
}

bool tagged_scalar(Type type) {
    return type.token && type.token <= UINT8_MAX &&
           scalar_argument(static_cast<Element>(type.token)) == type;
}

// Store the original System.Runtime TypeRef only on the method argument.
// The stack shape for (int, int) remains 2 as in a literal signature.
Type tuple_argument(const Module& module, const metadata::TypeNode& node) {
    namespace records = metadata::record_shape;
    const auto tag = records::closed(node, records::int_pair + 2);
    if (!tag) return {};
    const auto owner = node.children.front().type_token;
    if (!runtime(module, owner, "ValueTuple`2")) return {};
    return {Kind::ValueTuple, (uint32_t{tag} << 24) | (owner & rid_mask)};
}

Type tuple_argument_slot(const Module& module, Type argument) {
    const auto owner = 0x01000000u | (argument.token & rid_mask);
    const auto tag = tuple_argument_layout(argument, owner);
    if (!tag || !runtime(module, owner, "ValueTuple`2")) unsupported(0, "invalid tuple argument");
    return {Kind::ValueTuple, tag};
}

// Use the same identities for literal SZARRAY, T[] and a forwarded !n / !!n.
// A vector of a local enum or struct needs its own element token.
struct VectorShape {
    Element element;
    Kind kind;
    // Additional numeric storage is valid for locals, returned vectors
    // and closed T[] slots. Keep the existing literal signature boundary
    // for fields, function pointers and ordinary array parameters.
    bool projected = false;
};

constexpr VectorShape generic_vectors[] = {
    {Element::Boolean, Kind::BooleanArray, true},
    {Element::Char, Kind::CharArray},
    {Element::I1, Kind::I8Array, true},
    {Element::U1, Kind::ByteArray},
    {Element::I2, Kind::I16Array},
    {Element::U2, Kind::U16Array},
    {Element::I4, Kind::Array},
    {Element::U4, Kind::U32Array, true},
    {Element::I8, Kind::LongArray, true},
    {Element::U8, Kind::ULongArray, true},
    {Element::R4, Kind::SingleArray, true},
    {Element::R8, Kind::DoubleArray, true},
    {Element::Object, Kind::ObjectArray},
    {Element::String, Kind::StringArray},
};

Type vector_element(Element element) {
    if (element == Element::String) return {Kind::String};
    if (element == Element::Object) return {Kind::Object};
    return scalar_argument(element);
}

// The metadata decoders have checked the complete grammar and all coded
// indices. Project only accepted shapes, without recursive expansion.
class Slots {
public:
    Slots(const Module& module, FileRange range)
        : module_(module), bytes_(module.image.bytes, range), pos_(range.offset),
          end_(range.offset + range.size) {}

    uint8_t read() { return bytes_.read8(pos_++); }

    uint32_t compressed() {
        const uint32_t first = read();
        if (first < 0x80) return first;
        if (first >= 0xe0) throw ParseError{3, pos_ - 1, "invalid compressed integer"};
        const bool wide = first >= 0xc0;
        uint32_t value = first & (wide ? 0x1f : 0x3f);
        for (int i = 0; i < (wide ? 3 : 1); ++i) value = (value << 8) | read();
        if (value < (wide ? 0x4000u : 0x80u)) {
            throw ParseError{3, pos_ - (wide ? 4 : 2), "noncanonical compressed integer"};
        }
        return value;
    }

    void finish() const {
        if (pos_ != end_) throw ParseError{3, pos_, "trailing slot signature"};
    }

    Type closed_reference_slot(Shape& source) {
        const auto item = closed_reference();
        if (item != Type{}) source.commit(Shape(module_, {pos_, end_ - pos_}));
        return item;
    }

    // FNPTR, StandAloneMethodSig and a local static MethodDef share the
    // same payload grammar. Never consume a second local as part of this one.
    size_t inline_signature(indirect::Projection& output) {
        const auto start = pos_;
        if (end_ - pos_ < 3 || read() != 0) return 0;
        const auto count = compressed();
        if (count > slot_limit || count >= end_ - pos_) return 0;
        indirect::Projection projected;
        projected.elements.reserve(count + 1);
        projected.signature.parameters.reserve(count);
        for (uint32_t i = 0; i <= count; ++i) {
            Type type;
            auto tag = static_cast<Element>(read());
            if (tag == Element::RequiredModifier || tag == Element::OptionalModifier) {
                if (i > 32) return 0;
                const auto coded = compressed();
                if ((coded & 3u) != 1 || !(coded >> 2) || (coded >> 2) > module_.tables.count(1))
                    return 0;
                const auto token = 0x01000000u | (coded >> 2);
                const auto bit = i ? uint32_t{1} << (i - 1) : 0u;
                if (tag == Element::OptionalModifier) {
                    if (!i || !runtime(module_, token, "RequiresLocationAttribute",
                                       "System.Runtime.CompilerServices")) return 0;
                    projected.readonly_mask |= bit;
                    projected.location_mask |= bit;
                } else if (runtime(module_, token, "InAttribute", "System.Runtime.InteropServices")) {
                    if (!i) projected.readonly_result = true;
                    projected.readonly_mask |= bit;
                } else if (i && runtime(module_, token, "OutAttribute", "System.Runtime.InteropServices")) {
                    projected.out_mask |= bit;
                } else return 0;
                tag = static_cast<Element>(read());
                if (tag != Element::ByRef) return 0;
            }
            projected.elements.push_back(static_cast<uint8_t>(tag));
            switch (tag) {
            case Element::ByRef: {
                const auto item = static_cast<Element>(read());
                if (item == Element::I4) type = {Kind::ByRef};
                else if (i && item == Element::Boolean) type = {Kind::ByRef, static_cast<uint32_t>(item)};
                else if (i && (item == Element::I8 || item == Element::U8))
                    type = {Kind::NativeAddress, static_cast<uint32_t>(item)};
                else if (i && (item == Element::NativeInt || item == Element::NativeUInt))
                    type = {sizeof(void*) == 4 ? Kind::ByRef : Kind::NativeAddress,
                            static_cast<uint32_t>(item)};
                else return 0;
                break;
            }
            case Element::SzArray: {
                const auto item = static_cast<Element>(read());
                for (const auto& shape : generic_vectors)
                    if (!shape.projected && item == shape.element) type = {shape.kind};
                if (type == Type{}) return 0;
                break;
            }
            case Element::I1: case Element::U1: case Element::I2: case Element::U2: case Element::Char:
            case Element::U4:
                type = !i && tag == Element::U4 ? Type{Kind::I32} : scalar_argument(tag);
                break;
            default: {
                const auto raw = static_cast<uint8_t>(tag);
                if (!indirect::scalar(raw, !i, type)) return 0;
                break;
            }
            }
            if (i) projected.signature.parameters.push_back(type);
            else projected.signature.result = type;
        }
        output = std::move(projected);
        return pos_ - start;
    }

    Type slot(bool allow_void = false, bool function = false, const metadata::TypeNode* operand = nullptr) {
        const size_t start = pos_;
        auto tag = static_cast<Element>(read());
        if (tag == Element::RequiredModifier) {
            const auto modifier = named_token();
            tag = static_cast<Element>(read());
            if (tag == Element::Void && allow_void && definition && method_token &&
                runtime(module_, modifier, "IsExternalInit", "System.Runtime.CompilerServices") &&
                init_setter(module_, method_token)) return {Kind::Void};
            if (tag != Element::ByRef ||
                !runtime(module_, modifier, "InAttribute", "System.Runtime.InteropServices")) {
                unsupported(start, "unsupported required modifier");
            }
        }
        switch (tag) {
        case Element::Void:
            if (allow_void) return {Kind::Void};
            throw ParseError{3, start, "void slot"};
        case Element::Object: return {Kind::Object};
        case Element::String: return {Kind::String};
        case Element::I8:
        case Element::U8: return {Kind::I64};
        case Element::R4: return {Kind::F32};
        case Element::R8: return {Kind::F64};
        case Element::I4: return {Kind::I32};
        case Element::U4:
            // Keep unsigned storage identity for both instance and static
            // parameters. A runtime delegate may declare UInt32 as its
            // return only with a complete, checked provider signature.
            if (definition && allow_void && provider_invoke(module_, method_token, 9)) return {Kind::I32};
            if (definition && method_token &&
                (!allow_void || (module_.image.methods.at((method_token & rid_mask) - 1).flags & 0x10u)))
                return {Kind::I32, allow_void ? 0u : static_cast<uint32_t>(tag)};
            if (local || closing) return {Kind::I32, static_cast<uint32_t>(tag)};
            break;
        case Element::Boolean:
            if (closing) return {Kind::I32, static_cast<uint32_t>(tag)};
            if (definition || (!local && method_arguments && !method_arguments->empty()))
                return {Kind::I32, allow_void ? 0u : static_cast<uint32_t>(tag)};
            [[fallthrough]];
        case Element::I1:
        case Element::U1:
        case Element::I2:
        case Element::U2:
        case Element::Char:
            // Retain the exact element through local call binding. The frame
            // stores the narrow value, while the evaluation stack sees I4.
            if (local || closing || (definition && method_token))
                return {Kind::I32, static_cast<uint32_t>(tag)};
            break;
        case Element::TypedByRef:
            if (local) return {Kind::TypedRef};
            break;
        case Element::Var:
        case Element::MethodVar: {
            const auto type = argument(tag, !function && (local || closing || type_operand));
            if (type.kind == Kind::ValueTuple) {
                if (function || tag != Element::MethodVar || !tuple_arguments())
                    unsupported(start, "invalid tuple argument slot");
                return tuple_argument_slot(module_, type);
            }
            // Keep the TypeRef on the generic argument. Only an ordinary
            // frame slot may use the matching value representation.
            if (type.kind == Kind::HalfBits || type.kind == Kind::Decimal ||
                type.kind == Kind::Int128Bits || type.kind == Kind::UInt128Bits) {
                if (function || named_numeric_argument(module_, type.token) != type)
                    unsupported(start, "invalid named generic value slot");
                return {type.kind};
            }
            if (local) {
                if (const auto backing = enum_slot_storage(module_, type)) {
                    const auto storage = enum_scalar_storage(backing);
                    return backing > 9 ? Type{storage.kind} : storage;
                }
            }
            // Locals follow the same storage conventions as literal signatures.
            if (local && tagged_scalar(type) && type.token > static_cast<uint32_t>(Element::U4))
                return {type.kind};
            return type;
        }
        case Element::NativeInt:
            if (function) return {Kind::Function};
            return native_integer;
        case Element::NativeUInt: return native_integer;
        case Element::Pointer:
            if (local) {
                const auto element = static_cast<Element>(read());
                // A pointer local can spill only a checked frame block and its byte offset.
                // The indirect opcode, not the local slot, selects the access width.
                if (element == Element::I4 || element == Element::U1 || element == Element::R4)
                    return {Kind::StackPtr};
            }
            break;
        case Element::FunctionPointer: {
            if (!local) {
                if (!definition || !method_token || function) break;
                const auto& method = module_.image.methods.at((method_token & rid_mask) - 1);
                if (!(method.flags & 0x10u) || method.calling_convention) break;
            }
            if (pos_ >= indirect::method_witness) break;
            indirect::Projection signature;
            const auto offset = static_cast<uint32_t>(pos_);
            const auto n = inline_signature(signature);
            if (n) return indirect::Shape{module_.image.bytes.data() + offset, n}.local(offset);
            break;
        }
        case Element::Class:
        case Element::ValueType:
            return named(tag, start, allow_void, definition && method_token && !function, closing && !function);
        case Element::ByRef: {
            const auto element = static_cast<Element>(read());
            // Only local spills, parameters of direct static MethodDefs, and checked
            // local non-virtual instance methods or delegates can borrow a verified reference slot.
            if (!function && (!allow_void || element == Element::Object) && (local || (definition && method_token &&
                    ((module_.image.methods.at((method_token & rid_mask) - 1).flags & 0x10u) ||
                     (!allow_void && integer_instance_method(module_, module_.image.methods.at((method_token & rid_mask) - 1))))))) {
                Shape pointee(module_, {pos_ - 1, end_ - pos_ + 1});
                if (const auto borrow = struct_field_borrow::read(pointee); borrow != Type{}) {
                    pos_ = end_ - pointee.remaining();
                    return borrow;
                }
            }
            if (local && element == Element::U1) return {Kind::ByteAddress};
            // Keep exact pointee tags on local slots and local MethodDef parameters.
            // The receiver is implicit for instance methods and Invoke.
            if (!function && !allow_void &&
                (element == Element::Boolean || (definition && element == Element::U4) ||
                 narrow_integer_element(static_cast<uint32_t>(element)))) {
                const Type address{Kind::ByRef, static_cast<uint32_t>(element)};
                if (local) return address;
                if (definition && method_token) {
                    const auto& method = module_.image.methods.at((method_token & rid_mask) - 1);
                    if ((method.flags & 0x10u) || (element == Element::Boolean && method.name == ".ctor") ||
                        ((element == Element::Boolean || element == Element::U4 || narrow_integer_reference(address)) &&
                         integer_instance_method(module_, method)))
                        return address;
                }
            }
            // A local closed value keeps its complete layout identity
            // across direct MethodDef borrows. Returns and function pointers
            // do not acquire a new way to export an interior address.
            if (element == Element::GenericInst && !function && !allow_void &&
                (local || closed_static || (definition && method_token &&
                 (module_.image.methods.at((method_token & rid_mask) - 1).flags & 0x10u)))) {
                if (const auto buf = user_inline_buffer(); buf != Type{})
                    return {Kind::InlineBufferAddress, buf.token};
                if (const auto value = closed_value(); value != Type{})
                    return {Kind::StructAddress, value.token};
            }
            // A static helper can forward a caller-owned handler by ref. A
            // local alias, a result or a MemberRef has no such provenance.
            if (!function && !allow_void && definition && method_token && element == Element::ValueType) {
                const auto& method = module_.image.methods.at((method_token & rid_mask) - 1);
                Shape handle(module_, {pos_, end_ - pos_});
                uint32_t token = 0;
                if ((method.flags & 0x10u) && !method.calling_convention && handle.type_ref(token)) {
                    const auto type = module_.type(token);
                    if (type == Type{Kind::Interpolated} || type == Type{Kind::WriteHandler}) {
                        pos_ = end_ - handle.remaining();
                        return {type.kind == Kind::Interpolated ? Kind::InterpolatedAddress : Kind::WriteHandlerAddress};
                    }
                }
            }
            // Roslyn lowers ranges with a from-end bound through a byref
            // temporary so the same receiver supplies both Length and Slice.
            if (element == Element::GenericInst && !function && !allow_void &&
                (local || closing || (definition && method_token))) {
                const auto saved = pos_;
                const auto tag_kind = static_cast<Element>(read());
                const auto token = named_token();
                const auto arity = compressed();
                if (tag_kind == Element::ValueType && arity == 2 && kvp_slot::is_closed_pair_ref(module_, token)) {
                    const auto k = kvp_element();
                    const uint16_t v = k ? kvp_element() : uint16_t{0};
                    const auto pair = kvp_slot::pair_type(k, v);
                    if (kvp_slot::valid_pair(module_, pair)) return kvp_slot::address_type(pair);
                }
                pos_ = saved;
            }
            if (local && !function && element == Element::GenericInst) {
                Shape receiver(module_, {start, end_ - start});
                if (!receiver.take({0x10, 0x15, 0x11})) break;
                // A managed alias of an inline nullable is a local only.
                // Keep signedness and Boolean/Char distinct across ldobj/stobj.
                if (receiver.runtime("Nullable`1")) {
                    if (!receiver.take({1})) break;
                    const auto element_tag = receiver.take({2}) ? 2u : numeric_query::read_nullable_scalar(receiver);
                    if (element_tag != 2 && element_tag != 8 && element_tag != 10 &&
                        !numeric_query::nullable_i4(element_tag)) break;
                    pos_ = end_ - receiver.remaining();
                    if (element_tag == 2) return {Kind::NullableBoolAddress};
                    if (element_tag == 8) return {Kind::NullableAddress};
                    return {Kind::NullableNumericAddress, element_tag};
                }
                const bool immutable = receiver.runtime("ReadOnlySpan`1");
                if ((!immutable && !receiver.runtime("Span`1")) || !receiver.take({1, 3})) break;
                pos_ = end_ - receiver.remaining();
                const auto kind = immutable ? Kind::ReadOnlyCharSpan : Kind::CharSpan;
                return {Kind::CharSpanAddress, static_cast<uint32_t>(kind)};
            }
            if (element == Element::Char) return {Kind::CharAddress};
            // The stack carrier alone cannot identify a reference parameter.
            // Keep the exact pointee for local declarations and MethodDefs.
            if ((local || definition) && !function) {
                if (element == Element::NativeInt || element == Element::NativeUInt)
                    return {sizeof(void*) == 4 ? Kind::ByRef : Kind::NativeAddress,
                            static_cast<uint32_t>(element)};
                if (element == Element::I8 || element == Element::U8)
                    return {Kind::NativeAddress, static_cast<uint32_t>(element)};
            }
            if (element == Element::I8 || element == Element::U8) return {Kind::NativeAddress};
            if (element == Element::NativeInt || element == Element::NativeUInt)
                return {sizeof(void*) == 4 ? Kind::ByRef : Kind::NativeAddress};
            if (element == Element::R4 || element == Element::R8)
                return {Kind::NativeAddress, static_cast<uint32_t>(element)};
            const auto target = element_type(element, true);
            if (target == Type{Kind::I32}) return {Kind::ByRef};
            if (local_static_spec && !function && !allow_void && element == Element::MethodVar) {
                const auto address = closed_integer_borrow(target);
                if (address != Type{}) return address;
                const auto kvp_addr = kvp_slot::byref_of_generic_argument(module_, target);
                if (kvp_addr != Type{}) return kvp_addr;
                if (target == Type{Kind::String}) return {Kind::ReferenceAddress, 0u};
                if (target.kind == Kind::Object)
                    return {Kind::ReferenceAddress, target.token ? target.token : static_cast<uint32_t>(Kind::Object)};
            }
            if (local && !function && (element == Element::Var || element == Element::MethodVar)) {
                auto payload = closed_box_operand(target);
                if (target.kind == Kind::HalfBits && runtime(module_, target.token, "Half"))
                    payload = {Kind::HalfBits};
                if (boxed_address::supports(payload)) return boxed_address::address(payload);
            }
            if (target.kind == Kind::Rune) return {Kind::RuneAddress};
            if (target.kind == Kind::HashCode) return {Kind::HashCodeAddress};
            if (target.kind == Kind::Struct) return {Kind::StructAddress, target.token};
            if (target.kind == Kind::InlineBuffer) return {Kind::InlineBufferAddress, target.token};
            break;
        }
        case Element::Array: {
            if (!local && !type_operand && !definition && !closing) break;
            const auto array_element_tag = static_cast<Element>(read());
            uint32_t element = 0;
            Type substitution{};
            if (array_element_tag == Element::Var || array_element_tag == Element::MethodVar) {
                substitution = argument(array_element_tag);
            } else if (array_element_tag == Element::Class) {
                const auto item = named(array_element_tag, pos_ - 1);
                if (item.kind != Kind::Object || local_reference_vector(module_.classes, item.token) == Type{}) break;
                element = item.token;
            } else if (array_element_tag == Element::ValueType) {
                const auto item = named(array_element_tag, pos_ - 1);
                if (item.kind != Kind::Struct || ((item.token >> 24) != 2 && (item.token >> 24) != 1)) break;
                element = item.token;
            } else if (array_element_tag == Element::GenericInst) {
                const auto item = closed_value();
                if (item.kind != Kind::Struct) break;
                element = item.token;
            } else if (array_element_tag != Element::I4 && array_element_tag != Element::I8 &&
                       array_element_tag != Element::U8 && array_element_tag != Element::Object) break;
            const auto rank = compressed();
            if (!rank || rank > 32 || (rank == 1 && array_element_tag != Element::Class &&
                                      array_element_tag != Element::Object)) break;
            if (type_operand && operand && operand->kind == Element::Array && operand->rank == rank) {
                // read_type_spec validated the complete root, including signed bounds
                // and trailing bytes. Only the constructor sets instance dimensions.
                pos_ = end_;
            } else {
                // Storage declarations still require Roslyn's zero-based form.
                if (compressed() || compressed() != rank) break;
                for (uint32_t i = 0; i < rank; ++i) {
                    if (read() != 0) unsupported(start, "noncanonical rectangular array signature");
                }
            }
            if (substitution != Type{}) {
                const auto type = matrix_projection(module_, generic_argument_node(module_, substitution), rank);
                if (rectangular_type(type) || struct_matrix_rank(type)) return type;
                break;
            }
            if (array_element_tag == Element::Object) return object_matrix_type(rank);
            if (array_element_tag == Element::Class) return reference_matrix_type(element, rank);
            if (element) return struct_matrix_type(element, rank);
            if (array_element_tag == Element::I8) return matrix_type(Kind::I64, rank);
            if (array_element_tag == Element::U8) return matrix_type(Kind::U64, rank);
            return {Kind::SystemArray, rank};
        }
        case Element::SzArray: {
            const auto element = static_cast<Element>(read());
            const bool task_parameter = definition && !allow_void && !function;
            if ((local || ((definition || closing) && !function) || type_operand) &&
                (element == Element::Class || element == Element::GenericInst)) {
                Shape source(module_, {start, end_ - start});
                const auto weak = root_bind::read_wrapper_vector(source);
                if (weak != Type{}) {
                    pos_ = end_ - source.remaining();
                    return weak;
                }
            }
            if ((local || ((definition || closing) && !function) || type_operand) && element == Element::GenericInst) {
                if (struct_arrays || type_operand) {
                    if (const auto item = closed_value(); item != Type{}) return {Kind::StructArray, item.token};
                }
                if (const auto item = closed_reference(); item != Type{})
                    return {Kind::ObjectArray, item.token + (1u << 24)};
            }
            const bool nullable_vector = definition && method_token && !function;
            if ((local || type_operand || task_parameter || nullable_vector) && element == Element::GenericInst) {
                if (local || type_operand || nullable_vector) {
                    Shape enums(module_, {start, end_ - start});
                    uint32_t enum_token = 0;
                    if (enums.take({0x1d, 0x15, 0x11}) && enums.runtime("Nullable`1") &&
                        enums.take({1, 0x11}) && enums.type_def(enum_token) && enum_storage_tag(module_, enum_token)) {
                        pos_ = end_ - enums.remaining();
                        return {Kind::NullableIntegerArray, enum_token};
                    }
                    Shape numbers(module_, {start, end_ - start});
                    if (numbers.take({0x1d})) {
                        const auto item_tag = numeric_query::read_tag(numbers);
                        const auto array = numeric_query::nullable_array(numeric_query::value_type(item_tag));
                        if (array != Type{}) {
                            pos_ = end_ - numbers.remaining();
                            return array;
                        }
                    }
                }
                if (!local && !type_operand && !task_parameter) break;
                Shape pairs(module_, {start, end_ - start});
                if (pairs.take({0x1d}) && int_pair_shape(module_, pairs, 0)) {
                    pos_ = end_ - pairs.remaining();
                    return {Kind::IntPairArray};
                }
                Shape items(module_, {start, end_ - start});
                if (items.take({0x1d, 0x15, 0x12}) && items.runtime("Task`1", "System.Threading.Tasks") &&
                    items.take({1, 8})) {
                    pos_ = end_ - items.remaining();
                    return {Kind::TaskArray};
                }
                break;
            }
            if ((local || type_operand) && element == Element::Boolean) return {Kind::BooleanArray};
            if (element == Element::ValueType && !function && !type_operand &&
                (local || (definition && method_token && !closing))) {
                const auto saved = pos_;
                const auto token = named_token();
                if (const auto* storage = enum_array_storage(module_, token))
                    return {storage->kind, token};
                pos_ = saved;
            }
            if (task_parameter && !local && !type_operand && element == Element::ValueType) {
                Shape array(module_, {start, end_ - start});
                if (array.take({0x1d, 0x11}) && array.runtime("Decimal")) {
                    pos_ = end_ - array.remaining();
                    return {Kind::DecimalArray};
                }
            }
            if ((local || type_operand) && element == Element::ValueType) {
                const auto item = named(element, pos_ - 1);
                if (item.kind == Kind::RangeValue) return {Kind::RangeArray};
                if (local && item == Type{Kind::Decimal}) return {Kind::DecimalArray};
                if (local && item.kind == Kind::TimeSpan) return {Kind::TimeSpanArray};
                if (item.kind == Kind::I32 && item.token >> 24 == 2) return {Kind::Array, item.token};
                if ((struct_arrays || type_operand) && item.kind == Kind::Struct) return {Kind::StructArray, item.token};
                break;
            }
            for (const auto& shape : generic_vectors) {
                if (element != shape.element) continue;
                if (!shape.projected || local || type_operand || (allow_void && (definition || closing) && !function))
                    return {shape.kind};
                break;
            }
            if (element == Element::Class) {
                const auto token = named_token();
                if ((local || ((definition || closing) && !function) || type_operand) && (token >> 24) == 2) {
                    const auto vector = local_reference_vector(module_.classes, token);
                    if (vector != Type{}) return vector;
                }
                if (local || type_operand || ((definition || closing) && !function)) {
                    if (const auto* ref = ImportedClosure::array_element(module_, token))
                        return imported_vector(ref->canonical);
                }
                if ((local || type_operand) && web_encoder::unicode_range(module_, token))
                    return {Kind::UnicodeRangeArray};
                if (local && (token >> 24) == 1 && nested_zone_type(module_, token & rid_mask) == Kind::ZoneRule)
                    return {Kind::ZoneRuleArray};
                if ((local || type_operand) && runtime(module_, token, "Exception")) return {Kind::ExceptionArray};
                if (local && annotations::rule(module_, {Kind::Attribute, token}) == annotations::Rule::Base)
                    return {Kind::ValidationRules, token};
                if (local && (token >> 24) == 1 && access_model::local(module_, token & 0xffffff) ==
                    access_model::identity) return {Kind::IdentityArray};
                if (local && (token >> 24) == 1) {
                    const auto item = cert_data::local(module_, token & 0xffffff);
                    if (cert_data::can_array(item)) return {Kind::CertificateArray, item.token};
                }
                if ((local || type_operand) && runtime(module_, token, "WaitHandle", "System.Threading"))
                    return {Kind::SyncArray};
                // Direct static helpers share the invocation's Type[] store.
                // The verifier checks the complete MethodDef at both ends.
                if (definition && method_token && !function && !closing && !method_arguments && !type_arguments &&
                    (!allow_void || (module_.image.methods.at((method_token & rid_mask) - 1).flags & 0x10u)) &&
                    runtime(module_, token, "Type"))
                    return member_query::array(member_query::type);
                if (local) {
                    if (runtime(module_, token, "ParameterInfo", "System.Reflection"))
                        return member_query::array(member_query::parameter_info);
                    for (const auto& c : member_query::categories)
                        if (runtime(module_, token, c.name, c.item == member_query::type ? "System" : "System.Reflection"))
                            return member_query::array(c.item);
                }
                if ((local || type_operand || task_parameter) && runtime(module_, token, "Task", "System.Threading.Tasks")) {
                    return {Kind::TaskArray, 1};
                }
                if (local && runtime(module_, token, "Delegate")) return {Kind::DelegateArray};
                if (local && runtime(module_, token, "Module", "System.Reflection"))
                    return member_query::array({Kind::RuntimeModule});
                if ((local || ((definition || closing) && !function)) &&
                    (assembly_element(module_, token) || runtime(module_, token, "AssemblyName", "System.Reflection")))
                    return {Kind::AssemblyArray, token};
                if (local || definition) {
                    const auto array = dynamic_array(dynamic_type(module_, token));
                    if ((local && array.kind != Kind::Void) || array == dynamic_detail::metas) return array;
                }
                if ((token >> 24) == 2 && module_.classes.at(token).value_type) {
                    throw ParseError{3, start + 1, "array class signature targets a struct"};
                }
                break;
            }
            const auto target = (element == Element::Var || element == Element::MethodVar)
                ? argument(element, struct_arrays || type_operand) : element_type(element);
            if (element == Element::Var || element == Element::MethodVar) {
                if (enum_slot_storage(module_, target)) {
                    const auto* storage = enum_array_storage(module_, target.token);
                    return {storage->kind, target.token};
                }
                for (const auto& shape : generic_vectors) {
                    if (target == vector_element(shape.element)) return {shape.kind};
                }
                if (target.kind == Kind::Object && closed_identity(target.token)) {
                    const auto array = closed_reference_vector(module_, {Kind::TypeHandle, target.token});
                    if (array != Type{}) return array;
                }
                if (target.kind == Kind::Object) {
                    if (const auto* ref = ImportedClosure::array_element(module_, target.token))
                        return imported_vector(ref->canonical);
                }
                if (target.kind == Kind::Object && (target.token >> 24) == 2) {
                    const auto array = local_reference_vector(module_.classes, target.token);
                    if (array != Type{}) return array;
                }
            }
            if (target.kind == Kind::I32 && !tagged_scalar(target)) return {Kind::Array, target.token};
            if ((struct_arrays || type_operand) && target.kind == Kind::Struct) return {Kind::StructArray, target.token};
            break;
        }
        case Element::GenericInst: {
            // A generic kickoff and its generated MoveNext have disjoint
            // scopes. Do not treat a type variable as the caller's method
            // variable, even if both happen to have the same storage.
            if (!function && method_arguments && type_arguments) {
                Shape shape(module_, {start, end_ - start});
                const bool kickoff = type_arguments->empty() && method_arguments->size() == 1;
                const bool body = method_arguments->empty() && type_arguments->size() == 1;
                if (kickoff && (local || async_signature)) {
                    const auto arg = method_arguments->front();
                    const auto* scalar = local ? closed_async::scalar(arg) : async_signature;
                    uint32_t type = 0;
                    if (scalar && local && shape.take({0x15, 0x11}) && shape.type_def(type) &&
                        shape.take({1, 0x1e, 0})) {
                        const auto key = closed_async::machine(type, arg);
                        if (async_machine_type(module_, key)) {
                            pos_ = end_ - shape.remaining();
                            return {Kind::AsyncMachine, key};
                        }
                    }
                    if (async_signature) {
                        auto task = closed_async::take_task(shape, *async_signature, 0x1e);
                        if (task == Type{} && !allow_void) task = take_async_result(shape);
                        if (task.kind == Kind::TaskValue || (allow_void && task == async_signature->value)) {
                            pos_ = end_ - shape.remaining();
                            return task;
                        }
                    }
                }
                if (body && (local || type_operand) && shape.take({0x15, 0x11}) &&
                    shape.runtime("TaskAwaiter`1", "System.Runtime.CompilerServices") && shape.take({1, 0x13, 0})) {
                    if (const auto* scalar = closed_async::scalar(type_arguments->front())) {
                        pos_ = end_ - shape.remaining();
                        return scalar->task_awaiter;
                    }
                }
            }
            if (local || ((definition || closing) && !function) || type_operand) {
                // Only an instance overlay can publish an application
                // interface. Keep the complete caller TypeSpec, including
                // its exact assembly-qualified head and all arguments.
                const auto& contracts = module_.classes;
                for (auto it = contracts.lower_bound(0x1b000001u);
                     it != contracts.end() && it->first >> 24 == 27; ++it) {
                    if (!it->second.is_interface || it->second.generic) continue;
                    if (dynamic_variance::is_bcl_contract(module_, it->first)) continue;
                    const auto blob = module_.tables.blob(module_.tables.get(27, it->first & rid_mask, 0));
                    if (blob.size > end_ - start) continue;
                    const auto* bytes = module_.image.bytes.data();
                    if (std::equal(bytes + blob.offset, bytes + blob.offset + blob.size, bytes + start)) {
                        pos_ = start + blob.size;
                        return {Kind::Object, it->first};
                    }
                }
                if (const auto item = user_inline_buffer(); item != Type{}) return item;
                if (const auto item = closed_value(); item != Type{}) return item;
                if (const auto item = closed_reference(); item != Type{}) return item;
            }
            if (local || type_operand) {
                Shape roots(module_, {start, end_ - start});
                Type root_type;
                if (root_bind::closed(roots, root_type)) {
                    pos_ = end_ - roots.remaining();
                    return root_type;
                }
                Shape headers(module_, {start, end_ - start});
                if (const auto type = network_option::header_collection(headers)) {
                    pos_ = end_ - headers.remaining();
                    return {Kind::IoRecord, type};
                }
            }
            if (local || type_operand) {
                Shape vector(module_, {start, end_ - start});
                Type type;
                auto comparer = vector;
                if (total_order::signature(comparer, type)) {
                    pos_ = end_ - comparer.remaining();
                    return type;
                }
                if (isa_value(vector, type)) {
                    pos_ = end_ - vector.remaining();
                    return type;
                }
            }
            if (static_field) {
                Shape roots(module_, {start, end_ - start});
                Type root_type;
                if (root_bind::closed(roots, root_type) && root_type.kind == Kind::WeakTable) {
                    pos_ = end_ - roots.remaining();
                    return root_type;
                }
            }
            if (definition && !local && !type_operand && !function) {
                Shape roots(module_, {start, end_ - start});
                Type root_type;
                if (root_bind::closed(roots, root_type) &&
                    (!allow_void || (method_token && root_type.kind == Kind::WeakTarget))) {
                    pos_ = end_ - roots.remaining();
                    return root_type;
                }
            }
            const auto tag_kind = static_cast<Element>(read());
            const uint32_t token = named_token();
            const auto arity = compressed();
            if ((local || type_operand) && tag_kind == Element::ValueType && arity == 1 &&
                runtime(module_, token, "ReadOnlySpan`1")) {
                // A delegate span borrows the creating frame's snapshot.
                // Keep it restricted to locals, even in type operand parsing.
                auto element = Shape(module_, {pos_, end_ - pos_});
                if (local && element.take({0x12}) && element.runtime("Delegate")) {
                    pos_ = end_ - element.remaining();
                    return {Kind::ReadOnlyDelegateSpan};
                }
                auto cursor = Shape(module_, {pos_, end_ - pos_});
                if (cursor.take({0x11})) {
                    auto second = cursor;
                    if (cursor.runtime("GCGenerationInfo")) {
                        pos_ = end_ - cursor.remaining();
                        return {Kind::GenerationView};
                    }
                    if (second.runtime("TimeSpan")) {
                        pos_ = end_ - second.remaining();
                        return {Kind::PauseView};
                    }
                }
            }
            if (local && tag_kind == Element::Class && (arity == 1 || arity == 2)) {
                Shape grouped(module_, {start, end_ - start});
                const auto projection = grouping::shape(module_, grouped);
                if (grouping::type(projection)) {
                    pos_ = end_ - grouped.remaining();
                    return projection;
                }
            }
            if (!function && (local || type_operand || closing || (definition && method_token)) &&
                tag_kind == Element::ValueType && arity == 2 && kvp_slot::is_closed_pair_ref(module_, token)) {
                const auto saved = pos_;
                const auto k = kvp_element();
                const uint16_t v = k ? kvp_element() : uint16_t{0};
                const auto pair = kvp_slot::pair_type(k, v);
                if (kvp_slot::valid_pair(module_, pair)) return pair;
                pos_ = saved;
            }
            if ((local || type_operand || (definition && !allow_void && !function)) && arity == 2) {
                const auto mapped = int_map_named(module_, token);
                if (mapped.kind != Kind::Void) {
                    if (mapped.token == map_frozen_set) break;
                    if (mapped.kind == Kind::IntPair && tag_kind == Element::ValueType) {
                        const auto key = read();
                        const auto item = read();
                        const auto pair = integer_pair_type(key, item);
                        if (pair.kind == Kind::Void || (pair.token && !local && !type_operand)) break;
                        return pair;
                    }
                    if ((tag_kind == Element::Class) != (mapped.kind == Kind::IntMap) ||
                        (tag_kind != Element::Class && tag_kind != Element::ValueType) ||
                        static_cast<Element>(read()) != Element::I4 || static_cast<Element>(read()) != Element::I4)
                        break;
                    return mapped;
                }
            }
            if (arity == 1 && (tag_kind == Element::Class || tag_kind == Element::ValueType)) {
                Kind ll_kind = Kind::Void;
                if (linked_list_type_ref(module_, token, ll_kind) &&
                    ((tag_kind == Element::ValueType) == (ll_kind == Kind::LinkedListEnumerator))) {
                    const auto item = static_cast<Element>(read());
                    if (item == Element::I4 || item == Element::String) {
                        return {ll_kind, static_cast<uint32_t>(item)};
                    }
                    break;
                }
            }
            if ((local || type_operand) && arity == 1) {
                const auto frozen = frozen_named(module_, token);
                if (frozen.token == map_frozen_set) {
                    if ((tag_kind == Element::Class) != (frozen.kind == Kind::IntMap) ||
                        (tag_kind != Element::Class && tag_kind != Element::ValueType) ||
                        static_cast<Element>(read()) != Element::I4) break;
                    return frozen;
                }
            }
            const auto nullable_order = [&]() -> Type {
                if (static_cast<Element>(read()) != Element::ValueType) return {};
                const auto definition_token = named_token();
                if (definition_token >> 24 != 1 || !runtime(module_, definition_token, "Nullable`1") || read() != 1)
                    return {};
                return nullable_order_type(read());
            };
            if ((local || (definition && method_token && !function && !closing && !type_operand)) &&
                tag_kind == Element::Class && arity == 1 && token >> 24 == 1 &&
                runtime(module_, token, "IComparer`1", map_namespace)) {
                const auto element = static_cast<Element>(read());
                if (element == Element::GenericInst) {
                    const auto order = nullable_order();
                    if (order == Type{}) break;
                    return order_interface_type(order);
                }
                if (element == Element::ValueType) {
                    const auto argument = named_token();
                    if (argument >> 24 != 2 || !enum_storage_tag(module_, argument)) break;
                    validate_enum_storage(module_, argument);
                    return order_interface_type(local_comparer_type(argument, false));
                }
                const auto primitive = integer_order_type(static_cast<uint8_t>(element));
                if (primitive != Type{}) return order_interface_type(primitive);
                const auto extra = pq_extra_comparer_interface(static_cast<uint8_t>(element));
                if (extra != Type{}) return extra;
                if (element == Element::String) return {Kind::SortedSet, 0x100u | 14u};
                break;
            }
            if ((local || (definition && method_token && !function && !closing && !type_operand)) &&
                tag_kind == Element::Class && arity == 1 && token >> 24 == 1) {
                constexpr auto identity =
                    "System.Collections, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
                const bool order = assembly_type_ref(module_, token & rid_mask, "Comparer`1", map_namespace, identity);
                const bool equality = assembly_type_ref(module_, token & rid_mask, "EqualityComparer`1", map_namespace, identity) ||
                    runtime(module_, token, "IEqualityComparer`1", map_namespace);
                if (order || (local && equality)) {
                    const auto element = static_cast<Element>(read());
                    if (order && element == Element::I4) return int_order_slot;
                    if (order && element == Element::GenericInst) {
                        const auto closed = nullable_order();
                        if (closed == Type{}) break;
                        return closed;
                    }
                    if (!local) break;
                    if (element == Element::I4) return {Kind::IntComparer, 1};
                    if (order) {
                        const auto primitive = integer_order_type(static_cast<uint8_t>(element));
                        if (primitive.kind == Kind::IntComparer) return primitive;
                    }
                    if (element == Element::ValueType &&
                        assembly_type_ref(module_, token & rid_mask, equality ? "EqualityComparer`1" : "Comparer`1",
                                          map_namespace, identity)) {
                        const auto argument = named_token();
                        if (argument >> 24 == 2) {
                            if (enum_storage_tag(module_, argument)) {
                                validate_enum_storage(module_, argument);
                                return local_comparer_type(argument, equality);
                            }
                            const auto type = module_.classes.find(argument);
                            if (type != module_.classes.end() && type->second.value_type && !type->second.generic)
                                return local_comparer_type(argument, equality);
                            break;
                        }
                        if (runtime(module_, argument, "DateTime")) return time_comparer_type(Kind::DateTime, equality);
                        if (runtime(module_, argument, "TimeSpan")) return time_comparer_type(Kind::TimeSpan, equality);
                        if (runtime(module_, argument, "DateOnly")) return time_comparer_type(Kind::DateOnly, equality);
                        if (runtime(module_, argument, "TimeOnly")) return time_comparer_type(Kind::TimeOnly, equality);
                    }
                    break;
                }
            }
            if (local && !type_operand && !definition && !function && tag_kind == Element::Class && arity == 1 &&
                runtime(module_, token, "ICollection`1", map_namespace)) {
                Shape pairs(module_, {pos_, end_ - pos_});
                if (int_pair_shape(module_, pairs, 0)) {
                    pos_ = end_ - pairs.remaining();
                    return PairCollection::contract;
                }
            }
            if (local && tag_kind == Element::Class && arity == 1 &&
                runtime(module_, token, "IEnumerator`1", map_namespace)) {
                Shape pairs(module_, {pos_, end_ - pos_});
                if (int_pair_shape(module_, pairs, 0)) {
                    pos_ = end_ - pairs.remaining();
                    return {Kind::IntMap, map_pair_iterator};
                }
                {
                    Shape ls_cur(module_, {pos_, end_ - pos_});
                    if (const auto matched = linq_setops::match_sequence_or_cursor_arg(module_, token, true, ls_cur);
                        matched.kind != Kind::Void) {
                        pos_ = end_ - ls_cur.remaining();
                        return matched;
                    }
                }
                const auto item = static_cast<Element>(read());
                if (item == Element::I4) return {Kind::IntMap, map_element_iterator};
                break;
            }
            if (local && tag_kind == Element::Class && arity == 1 &&
                runtime(module_, token, "IEnumerable`1", map_namespace)) {
                Shape pairs(module_, {pos_, end_ - pos_});
                if (int_pair_shape(module_, pairs, 0)) {
                    pos_ = end_ - pairs.remaining();
                    return {Kind::IntMap, map_sequence};
                }
            }
            if (local && tag_kind == Element::Class && arity == 1) {
                if (const auto instrument = metric::family(module_, token); instrument.kind != Kind::Void) {
                    if (static_cast<Element>(read()) == Element::I4) return instrument;
                    break;
                }
                if (token >> 24 == 1) {
                    constexpr auto parallel =
                        "System.Linq.Parallel, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
                    const auto row = token & rid_mask;
                    const bool ordered = assembly_type_ref(module_, row, "OrderedParallelQuery`1", "System.Linq", parallel);
                    if (ordered || assembly_type_ref(module_, row, "ParallelQuery`1", "System.Linq", parallel)) {
                        Shape item(module_, {pos_, end_ - pos_});
                        const auto item_tag = numeric_query::read_tag(item);
                        if (!ordered && item_tag && item_tag != 8) {
                            pos_ = end_ - item.remaining();
                            return {Kind::QueryNumbers, item_tag | numeric_query::parallel};
                        }
                        if (static_cast<Element>(read()) == Element::I4)
                            return {Kind::IntEnumerable, ordered ? 4u : 3u};
                        break;
                    }
                }
                constexpr auto generic_ns = "System.Collections.Generic";
                const bool stream = runtime(module_, token, "IAsyncEnumerable`1", generic_ns);
                if (stream || runtime(module_, token, "IAsyncEnumerator`1", generic_ns)) {
                    Shape element(module_, {pos_, end_ - pos_});
                    const bool typed = element.take({0x15, 0x12});
                    if ((typed || element.take({0x12})) &&
                        element.runtime(typed ? "Task`1" : "Task", "System.Threading.Tasks") &&
                        (!typed || element.take({1, 8}))) {
                        pos_ = end_ - element.remaining();
                        return {Kind::TaskService, (stream ? 7u : 9u) + typed};
                    }
                }
                if (runtime(module_, token, "IAsyncEnumerator`1", "System.Collections.Generic")) {
                    if (static_cast<Element>(read()) == Element::I4) return {Kind::AsyncCursor};
                    break;
                }
                if (runtime(module_, token, "IAsyncEnumerable`1", "System.Collections.Generic")) {
                    if (static_cast<Element>(read()) == Element::I4) return {Kind::IntEnumerable, 1};
                    break;
                }
                if (token >> 24 == 1 && assembly_type_ref(module_, token & rid_mask, "IOrderedAsyncEnumerable`1",
                    "System.Linq", "System.Linq.AsyncEnumerable, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0")) {
                    if (static_cast<Element>(read()) == Element::I4) return {Kind::IntEnumerable, 2};
                    break;
                }
                if (token >> 24 == 1 && assembly_type_ref(module_, token & rid_mask, "EnumerableQuery`1",
                    "System.Linq", "System.Linq.Queryable, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0")) {
                    if (static_cast<Element>(read()) == Element::I4) return queryable::sequence;
                    break;
                }
                if (dynamic_detail::named(module_, token, "IQueryable`1", "System.Linq") ||
                    dynamic_detail::named(module_, token, "IOrderedQueryable`1", "System.Linq")) {
                    if (static_cast<Element>(read()) != Element::I4) break;
                    return dynamic_detail::named(module_, token, "IOrderedQueryable`1", "System.Linq")
                        ? queryable::ordered : queryable::sequence;
                }
                if (token >> 24 == 1 && assembly_type_ref(module_, token & rid_mask, "IOrderedEnumerable`1",
                    "System.Linq", "System.Linq, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0")) {
                    if (static_cast<Element>(read()) == Element::I4) return {Kind::IntOrdered};
                    break;
                }
                Shape lambda(module_, {start, end_ - start});
                if (dynamic_lambda_shape(module_, lambda)) {
                    pos_ = end_ - lambda.remaining();
                    return dynamic_detail::lambda_expr;
                }
                Shape parameters(module_, {start, end_ - start});
                if (dynamic_parameter_view(module_, parameters)) {
                    pos_ = end_ - parameters.remaining();
                    return dynamic_detail::parameter_view;
                }
                Shape expressions(module_, {start, end_ - start});
                if (dynamic_expression_view(module_, expressions)) {
                    pos_ = end_ - expressions.remaining();
                    return dynamic_detail::expression_view;
                }
                Shape handlers(module_, {start, end_ - start});
                if (dynamic_handler_view(module_, handlers)) {
                    pos_ = end_ - handlers.remaining();
                    return dynamic_detail::handler_view;
                }
                Shape cases(module_, {start, end_ - start});
                if (dynamic_case_view(module_, cases)) {
                    pos_ = end_ - cases.remaining();
                    return dynamic_detail::case_view;
                }
            }
            // Direct managed calls can pass an arena handle by value. Only
            // a local MethodDef has the owner and flags needed to verify it.
            if (definition && method_token && !function && arity == 1 &&
                tag_kind == Element::Class && list_type_ref(module_, token, false)) {
                const auto& method = module_.image.methods.at((method_token & rid_mask) - 1);
                const bool instance = !(method.flags & 0x10u);
                if (method.calling_convention != (instance ? 0x20u : 0u) ||
                    static_cast<Element>(read()) != Element::I4) break;
                if (instance || allow_void) {
                    const auto& owner = module_.classes.at(declaring_type(module_, method_token));
                    if (owner.generic || owner.delegate || owner.value_type || owner.is_interface ||
                        (instance && !owner.instance_supported)) break;
                }
                return {Kind::IntList};
            }
            if (definition && !allow_void && !function && tag_kind == Element::Class && arity == 1 &&
                runtime(module_, token, "TaskCompletionSource`1", "System.Threading.Tasks")) {
                if (const auto* family = async_scalar(read())) return family->source;
                break;
            }
            if (definition && (allow_void || (method_token && !function)) &&
                tag_kind == Element::ValueType && arity == 1 &&
                runtime(module_, token, "ValueTask`1", "System.Threading.Tasks")) {
                if (const auto* family = async_scalar(read())) return family->value;
                break;
            }
            if (definition && tag_kind == Element::Class && arity == 1 &&
                runtime(module_, token, "Task`1", "System.Threading.Tasks")) {
                const auto* family = async_scalar(read());
                if (family && (allow_void || family == &async_i32 || (method_token && !function)))
                    return family->task;
                break;
            }
            // An in-module helper can receive the same per-invocation
            // collection handle as a local. Do not admit it to static storage.
            if ((local || type_operand || (definition && !allow_void && !function)) && arity == 1) {
                const auto kind = immutable_array_kind(module_, token);
                if (kind != Kind::Void) {
                    const auto expected = kind == Kind::IntArrayBuilder ? Element::Class : Element::ValueType;
                    if (expected != tag_kind || static_cast<Element>(read()) != Element::I4) break;
                    return {kind};
                }
            }
            if ((local || type_operand || (definition && !allow_void && !function)) &&
                tag_kind == Element::Class && arity == 2 && sorted_list_ref(module_, token)) {
                const auto k = static_cast<Element>(read());
                const auto v = static_cast<Element>(read());
                if (k == Element::I4 && v == Element::I4) return {Kind::IntSortedList};
                if (k == Element::I4 && v == Element::String) return {Kind::IntStringSortedList};
                if (k == Element::String && v == Element::I4) return {Kind::StringIntSortedList};
                break;
            }
            if ((local || type_operand || (definition && !function)) &&
                tag_kind == Element::Class && arity == 2) {
                uint8_t sub = 0;
                if (pq_type_ref(module_, token, sub)) {
                    const auto elem = pq_tag_from_cli(read());
                    const auto prio = pq_tag_from_cli(read());
                    if (elem == PqElemTag::None || !pq_is_supported_priority(prio)) break;
                    return {Kind::LinkedPriorityQueue, pq_type_token(elem, prio, sub)};
                }
            }
            if ((local || type_operand || (definition && !function)) &&
                tag_kind == Element::Class && arity == 1 &&
                linear_container_kind(module_, token) == Kind::IntSortedSet) {
                const auto item = static_cast<Element>(read());
                if (item == Element::I4) return {Kind::IntSortedSet};
                if (item == Element::String) return {Kind::SortedSet, 14u};
                break;
            }
            if ((local || type_operand || (definition && !allow_void && !function)) &&
                tag_kind == Element::Class && arity == 1) {
                if (local && (token >> 24) == 1) {
                    constexpr auto identity =
                        "System.Collections, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
                    constexpr auto ns = "System.Collections.Generic";
                    const auto rid = token & 0xffffffu;
                    const auto equality = assembly_type_ref(module_, rid, "EqualityComparer`1", ns, identity) ||
                                          runtime_type(module_, rid, "IEqualityComparer`1", ns);
                    if (equality || assembly_type_ref(module_, rid, "Comparer`1", ns, identity) ||
                        runtime_type(module_, rid, "IComparer`1", ns)) {
                        if (static_cast<Element>(read()) == Element::I4) return {Kind::IntComparer, equality ? 1u : 0u};
                        break;
                    }
                }
                const auto immutable = persistent::reference(module_, token);
                if (immutable != Kind::Void) {
                    if (static_cast<Element>(read()) == Element::I4) return {immutable};
                    break;
                }
                if (readonly_builder_ref(module_, token)) {
                    if (static_cast<Element>(read()) == Element::I4) return {Kind::ReadOnlyBuilder};
                    break;
                }
                const auto container = linear_container_kind(module_, token);
                if (container == Kind::IntStack) {
                    const auto elem = static_cast<Element>(read());
                    if (elem == Element::I4) return {Kind::IntStack};
                    if (elem == Element::I8 || elem == Element::String || elem == Element::Object)
                        return {Kind::IntStack, static_cast<uint32_t>(elem)};
                    break;
                }
                if (linear_container(container)) {
                    const auto elem = static_cast<Element>(read());
                    if (elem == Element::I4) return {container};
                    if (container == Kind::IntHashSet && elem == Element::String) return string_hash_set_type;
                    if (container == Kind::IntQueue) {
                        if (elem == Element::String) return {Kind::StringQueue};
                        if (elem == Element::Object) return {Kind::ObjectQueue};
                    }
                    break;
                }
            }
            if ((local || type_operand) && arity == 1) {
                if (tag_kind == Element::Class) {
                    const auto family = buffer_owner::owner(module_, token);
                    if (family != buffer_owner::invalid) {
                        const auto element = static_cast<Element>(read());
                        if (element == Element::I4 || element == Element::U1)
                            return {Kind::BufferOwner, family + (element == Element::I4 ? 1u : 0u)};
                        break;
                    }
                }
                if (tag_kind == Element::ValueType) {
                    const auto cursor_type = byte_sequence::owner(module_, token);
                    if (cursor_type == byte_sequence::reader || cursor_type == byte_sequence::sequence ||
                        cursor_type == byte_sequence::iterator) {
                        if (static_cast<Element>(read()) != Element::U1) break;
                        return cursor_type;
                    }
                }
                Shape async_shape(module_, {start, end_ - start});
                const auto async = async_type(async_shape, module_);
                if (async.kind != Kind::Void) {
                    pos_ = end_ - async_shape.remaining();
                    return async;
                }
                const bool value = tag_kind == Element::ValueType;
                if (value) {
                    Shape task(module_, {pos_, end_ - pos_});
                    if (task.take({0x12}) && task.runtime("Task", "System.Threading.Tasks")) {
                        const bool span = runtime(module_, token, "ReadOnlySpan`1");
                        if (span || task_inline_type(module_, token)) {
                            pos_ = end_ - task.remaining();
                            return span ? Type{Kind::TaskSpan, 1} : Type{Kind::TaskInline, token | 0x80000000u};
                        }
                    }
                    Shape element(module_, {pos_, end_ - pos_});
                    if (element.take({0x15, 0x12}) && element.runtime("Task`1", "System.Threading.Tasks") &&
                        element.take({1, 8})) {
                        const bool span = runtime(module_, token, "ReadOnlySpan`1");
                        if (span || task_inline_type(module_, token)) {
                            pos_ = end_ - element.remaining();
                            return span ? Type{Kind::TaskSpan} : Type{Kind::TaskInline, token};
                        }
                    }
                    if (inline_array_capacity(module_, token)) {
                        const auto saved = pos_;
                        const auto elem = static_cast<Element>(read());
                        uint8_t inline_tag = 0;
                        if (elem == Element::Var || elem == Element::MethodVar) {
                            const auto resolved = argument(elem);
                            if (resolved == Type{Kind::String}) inline_tag = 14;
                            else if (resolved == Type{Kind::Object}) inline_tag = 28;
                            else if (resolved == Type{Kind::I32}) inline_tag = 8;
                            else if (resolved == Type{Kind::I64}) inline_tag = 10;
                            else if (resolved == Type{Kind::F32}) inline_tag = 12;
                            else if (resolved == Type{Kind::F64}) inline_tag = 13;
                            else if (resolved.kind == Kind::I32 && resolved.token >= 2 && resolved.token <= 9)
                                inline_tag = static_cast<uint8_t>(resolved.token);
                            else if (resolved == Type{Kind::I64, 11}) inline_tag = 11;
                        } else {
                            inline_tag = static_cast<uint8_t>(elem);
                        }
                        const auto buffer = inline_buffer_type(module_, token, inline_tag);
                        if (buffer != Type{}) return buffer;
                        pos_ = saved;
                    }
                }
                if (value) {
                    const auto iterator = iterator_ref(module_, token);
                    if (iterator.kind != Kind::Void) {
                        const auto elem = static_cast<Element>(read());
                        if (elem == Element::I4) return iterator;
                        if (iterator == container_iterator(Kind::IntHashSet) && elem == Element::String)
                            return string_hash_iterator;
                        if (iterator == Type{Kind::IntListEnumerator, static_cast<uint32_t>(IteratorFamily::Sorted)} &&
                            elem == Element::String) return {Kind::SortedSetEnumerator, 14u};
                        break;
                    }
                }
                if ((value || tag_kind == Element::Class) && list_type_ref(module_, token, value)) {
                    const auto item = static_cast<Element>(read());
                    if (!value && local) {
                        const auto kind = closed_list_kind(static_cast<uint8_t>(item));
                        if (kind != Kind::Void) return {kind};
                    }
                    if (item == Element::I4 || (value && local && item == Element::Var &&
                        type_arguments && type_arguments->size() == 1 && argument(item) == Type{Kind::I32})) {
                        return {value ? Kind::IntListEnumerator : Kind::IntList};
                    }
                    break;
                }
                const auto task = task_shape(tag_kind, token);
                if (task.kind != Kind::Void) return task;
            }
            if (tag_kind == Element::Class && (local || type_operand || static_field)) {
                Shape site(module_, {start, end_ - start});
                const auto resolved = dynamic_site_shape(module_, site);
                if (dynamic_site(resolved) || (!static_field && dynamic_target(resolved))) {
                    pos_ = end_ - site.remaining();
                    return resolved;
                }
            }
            if ((local || definition || type_operand) && tag_kind == Element::Class &&
                (arity == 1 || arity == 2) &&
                runtime(module_, token, arity == 1 ? "Lazy`1" : "Lazy`2")) {
                Shape arg_shape(module_, {pos_, end_ - pos_});
                Type lazy_type;
                if (lazy_parse_argument(module_, arity, arg_shape, lazy_type)) {
                    pos_ = end_ - arg_shape.remaining();
                    return lazy_type;
                }
                break;
            }
            if (tag_kind == Element::Class && arity == 1) {
                if (runtime(module_, token, "IObserver`1") || runtime(module_, token, "IObservable`1")) {
                    if (static_cast<Element>(read()) != Element::I4) break;
                    return runtime(module_, token, "IObserver`1") ? observer_int : observable_int;
                }
                if ((local || type_operand) && (runtime(module_, token, "MemoryManager`1", "System.Buffers") ||
                    runtime(module_, token, "IMemoryOwner`1", "System.Buffers"))) {
                    if (static_cast<Element>(read()) != Element::I4) break;
                    return runtime(module_, token, "MemoryManager`1", "System.Buffers") ? manager_type : memory_owner_type;
                }
                if ((local || type_operand || definition) &&
                    runtime(module_, token, "StrongBox`1", "System.Runtime.CompilerServices")) {
                    if (static_cast<Element>(read()) == Element::I4) return {Kind::StrongBox};
                    break;
                }
                if ((local || type_operand) && runtime(module_, token, "SearchValues`1", "System.Buffers")) {
                    const auto element = static_cast<Element>(read());
                    if (element == Element::Char) return {Kind::SearchChars};
                    if (element == Element::String) return {Kind::SearchStrings};
                    break;
                }
                if (local && !type_operand && !definition && !function && pos_ < end_ &&
                    static_cast<Element>(bytes_.read8(pos_)) == Element::I4) {
                    const auto view = list_interface::contract(module_, token);
                    const auto set = set_interface::contract(module_, token);
                    if (set == set_interface::writable || set == set_interface::readable) {
                        read();
                        return set;
                    }
                    if (list_interface::view(view)) {
                        read();
                        return view;
                    }
                }
                if (local || type_operand || definition) {
                    const bool list = runtime(module_, token, "IList`1", "System.Collections.Generic");
                    if (list || runtime(module_, token, "ICollection`1", "System.Collections.Generic")) {
                        const auto element = static_cast<Element>(read());
                        if (!list && local && element == Element::I4) return {Kind::IntMap, map_collection};
                        if (element == Element::String) return {Kind::StringList};
                        if (list && !definition && element == Element::Boolean) return {Kind::BooleanList};
                        break;
                    }
                }
            }
            if (!local && !function && tag_kind == Element::Class && arity == 1 &&
                (runtime(module_, token, "IEnumerable`1", "System.Collections.Generic") ||
                 runtime(module_, token, "IEnumerator`1", "System.Collections.Generic"))) {
                const bool is_cur = runtime(module_, token, "IEnumerator`1", "System.Collections.Generic");
                if (definition || closing) {
                    Shape s(module_, {pos_, end_ - pos_});
                    if (const auto matched = linq_setops::match_sequence_or_cursor_arg(module_, token, is_cur, s);
                        matched.kind != Kind::Void) {
                        pos_ = end_ - s.remaining();
                        return matched;
                    }
                }
                if (is_cur) break;
                const auto saved = pos_;
                const auto element = static_cast<Element>(read());
                if (element == Element::String) return linq_setops::string_sequence;
                // Keep the closed argument identity before reducing integer stack widths.
                // An open MethodDef has no actual arguments to substitute here.
                if ((definition || closing) && (element == Element::I4 ||
                    (closing && (element == Element::Var || element == Element::MethodVar) &&
                     argument(element) == Type{Kind::I32}))) return {Kind::IntEnumerable};
                if (element == Element::String) return {Kind::IoRecord, network_option::header_values};
                if (element == Element::Class) {
                    const auto item = named_token();
                    if ((definition || closing) && assembly_element(module_, item))
                        return {Kind::AssemblyEnumerable, item};
                    if (runtime(module_, item, "Exception")) return {Kind::ExceptionList, 1};
                }
                pos_ = saved;
                break;
            }
            if (local && tag_kind == Element::Class && arity == 1 &&
                (runtime(module_, token, "IEnumerable`1", "System.Collections.Generic") ||
                 runtime(module_, token, "IEnumerator`1", "System.Collections.Generic"))) {
                const bool is_cur = runtime(module_, token, "IEnumerator`1", "System.Collections.Generic");
                {
                    Shape s(module_, {pos_, end_ - pos_});
                    if (const auto matched = linq_setops::match_sequence_or_cursor_arg(module_, token, is_cur, s);
                        matched.kind != Kind::Void) {
                        pos_ = end_ - s.remaining();
                        return matched;
                    }
                }
                if (is_cur) break;
                Shape numeric(module_, {pos_, end_ - pos_});
                const auto item_tag = numeric_query::read_tag(numeric);
                if (item_tag && item_tag != 8) {
                    pos_ = end_ - numeric.remaining();
                    return {Kind::QueryNumbers, item_tag};
                }
                const auto element = static_cast<Element>(read());
                if (element == Element::String) return {Kind::IoRecord, network_option::header_values};
                if (element == Element::I4 ||
                    ((element == Element::Var || element == Element::MethodVar) &&
                     argument(element) == Type{Kind::I32})) return {Kind::IntEnumerable};
                if (element != Element::Class) break;
                const auto item = named_token();
                if (assembly_element(module_, item)) return {Kind::AssemblyEnumerable, item};
                if (runtime(module_, item, "Exception")) return {Kind::ExceptionList, 1};
                if ((item >> 24) == 1) {
                    const auto projection = claims::type(module_, item & 0xffffff);
                    if (projection == claims::claim) return claims::claim_view;
                    if (projection == claims::identity) return claims::identity_view;
                }
                break;
            }
            if (tag_kind == Element::Class && arity == 1 &&
                runtime(module_, token, "ReadOnlyCollection`1", "System.Collections.ObjectModel")) {
                const auto element = static_cast<Element>(read());
                if ((local || type_operand) && element == Element::I4) return {Kind::ReadOnlyArray};
                if (element == Element::Class && runtime(module_, named_token(), "Exception")) {
                    return {Kind::ExceptionList};
                }
                if (local || type_operand) unsupported(start, "expected ReadOnlyCollection<Exception>");
                break;
            }
            if (local && tag_kind == Element::ValueType && arity == 1 &&
                delegate_enumerator_type(module_, token)) {
                auto limit = end_;
                const auto arg = iteration_delegate(module_, pos_, limit);
                if (arg.token) {
                    pos_ = limit;
                    return {Kind::DelegateEnumerator, arg.token};
                }
                if (static_cast<Element>(read()) != Element::Class ||
                    !runtime(module_, named_token(), "Delegate")) {
                    unsupported(start, "expected closed delegate for invocation list enumerator");
                }
                return {Kind::DelegateEnumerator};
            }
            const auto family = tag_kind == Element::Class ? delegate_family(module_, token, arity) :
                                                            DelegateFamily::Unbound;
            if (family != DelegateFamily::Unbound ||
                (tag_kind == Element::Class && ImportedClosure::delegate(module_, token))) {
                const bool span = family == DelegateFamily::SpanAction || family == DelegateFamily::ReadOnlySpanAction;
                if (family == DelegateFamily::Func && arity == 2) {
                    Shape provider(module_, {start, end_ - start});
                    if (const auto* result = provider_result(provider)) {
                        pos_ = end_ - provider.remaining();
                        const auto type = delegate_spec(module_, start, pos_);
                        if (type.kind != Kind::Delegate || provider_result(module_, type.token) != result)
                            unsupported(start, "missing provider delegate TypeSpec");
                        return type;
                    }
                    Shape projection(module_, {start, end_ - start});
                    if (const auto item_tag = numeric_query::projection(projection)) {
                        pos_ = end_ - projection.remaining();
                        const auto type = delegate_spec(module_, start, pos_);
                        if (type.kind != Kind::Delegate ||
                            numeric_query::selector(module_, type.token & rid_mask) != item_tag)
                            unsupported(start, "missing numeric selector TypeSpec");
                        return type;
                    }
                }
                // Walk only the supported literal shapes to locate the end of
                // the inline encoding, then validate its canonical declaration.
                for (uint32_t i = 0; i < arity; ++i) {
                    const auto arg = static_cast<Element>(read());
                    if (!i && arg == Element::SzArray &&
                        (family == DelegateFamily::Action || family == DelegateFamily::Func)) {
                        const auto element = static_cast<Element>(read());
                        if (element == Element::I4 && family == DelegateFamily::Func) continue;
                        const bool typed = element == Element::GenericInst;
                        if (typed ? static_cast<Element>(read()) != Element::Class : element != Element::Class)
                            unsupported(start, "unsupported continuation array element");
                        if (!runtime(module_, named_token(), typed ? "Task`1" : "Task", "System.Threading.Tasks") ||
                            (typed && (compressed() != 1 || static_cast<Element>(read()) != Element::I4)))
                            unsupported(start, "unsupported continuation array element");
                    } else if (arg == Element::Class) {
                        named_token();
                    } else if ((family == DelegateFamily::Func || family == DelegateFamily::Action) &&
                               !i && arg == Element::GenericInst) {
                        if (static_cast<Element>(read()) != Element::Class ||
                            !runtime(module_, named_token(), "Task`1", "System.Threading.Tasks") ||
                            compressed() != 1 || static_cast<Element>(read()) != Element::I4) {
                            unsupported(start, "unsupported task continuation signature");
                        }
                    } else if ((family == DelegateFamily::Func || family == DelegateFamily::Converter) &&
                               arg == Element::SzArray && static_cast<Element>(read()) == Element::I4) {
                        continue;
                    } else if (span && !i && (arg == Element::Char || arg == Element::U1)) {
                        continue;
                    } else if (family == DelegateFamily::Func && arity == 3 && i == 2 && arg == Element::NativeInt) {
                        continue;
                    } else if (family == DelegateFamily::Unbound && arg == Element::Boolean) {
                        // The application declaration below decides whether this
                        // argument supplies a Boolean result or an unsupported slot.
                        continue;
                    } else if (family == DelegateFamily::Func && arity == 1 && i == 0 &&
                               (arg == Element::Char ||
                                arg == Element::I1 || arg == Element::U1 || arg == Element::I2 ||
                                arg == Element::U2 || arg == Element::U4 || arg == Element::I8 ||
                                arg == Element::U8 || arg == Element::R4 || arg == Element::R8)) {
                        continue;
                    } else if (family == DelegateFamily::Func && arity == 1 && i == 0 && arg == Element::ValueType) {
                        named_token();
                    } else if (family == DelegateFamily::Func && i + 1 == arity && arg == Element::Boolean) {
                        continue;
                    } else if (arg != Element::I4 && arg != Element::String && arg != Element::Object) {
                        unsupported(start, "unsupported delegate argument");
                    }
                }
                auto type = delegate_spec(module_, start, pos_);
                if (!type.token) type = {Kind::Delegate, embedded_delegate_key(module_, start, pos_)};
                if (!type.token) type = {Kind::Delegate, inline_delegate_key(module_, start, pos_)};
                Signature invocation;
                if (!declared_delegate_invocation(module_, type.token, invocation)) {
                    unsupported(start, "missing or unsupported delegate TypeSpec");
                }
                return type;
            }
            // Only a direct MethodDef or its local static specialization
            // can introduce by-value parameters. Reuse the same shape for
            // the closed locals and initobj operands of that method.
            const bool value = tag_kind == Element::ValueType;
            const bool tuple_slot = value && !function &&
                ((definition && method_token && !closing) || local_static_spec);
            if ((local || type_operand || tuple_slot || (allow_void && value)) && arity >= 1 && arity <= 8) {
                if (tuple_owner(token, arity, value)) {
                    if ((local || type_operand || tuple_slot) && value && arity == 2) {
                        Shape record(module_, {start, end_ - start});
                        if (const auto projected = mixed_tuple(record, tuple_arguments())) {
                            pos_ = end_ - record.remaining();
                            return {Kind::ValueTuple, projected};
                        }
                        Shape pair_shape(module_, {start, end_ - start});
                        if (const auto pair = linq_setops::match_pair_shape(pair_shape, false);
                            pair != linq_setops::Elem::Int) {
                            pos_ = end_ - pair_shape.remaining();
                            return linq_setops::elem_value_type(pair);
                        }
                    }
                    return tuple(start, tag_kind, arity);
                }
            }
            if (tag_kind != Element::ValueType || arity != 1) break;
            if ((definition || local || type_operand) && runtime(module_, token, "Nullable`1")) {
                Shape numeric(module_, {pos_, end_ - pos_});
                const auto item_tag = numeric_query::read_nullable_scalar(numeric);
                if (item_tag && item_tag != 8) {
                    pos_ = end_ - numeric.remaining();
                    return {Kind::NullableNumeric, item_tag};
                }
            }
            const auto element = static_cast<Element>(read());
            if ((closing || local || type_operand) && !function &&
                (element == Element::MethodVar || element == Element::Var) &&
                (runtime(module_, token, "Span`1") || runtime(module_, token, "ReadOnlySpan`1") ||
                 runtime(module_, token, "Memory`1") || runtime(module_, token, "ReadOnlyMemory`1"))) {
                const auto scalar = argument(element);
                const bool readonly = runtime(module_, token, "ReadOnlyMemory`1");
                if (readonly || runtime(module_, token, "Memory`1")) {
                    if (scalar == scalar_argument(Element::Char))
                        return {readonly ? Kind::ReadOnlyCharMemory : Kind::CharMemory};
                    if (scalar == scalar_argument(Element::U1))
                        return {readonly ? Kind::ReadOnlyByteMemory : Kind::ByteMemory};
                    if (scalar == scalar_argument(Element::I4)) return {readonly ? Kind::ReadOnlyMemory : Kind::Memory};
                    if (scalar == Type{Kind::Object})
                        return {readonly ? Kind::ReadOnlyObjectMemory : Kind::ObjectMemory};
                    unsupported(start, "unsupported closed memory element");
                }
                const bool ro_span = runtime(module_, token, "ReadOnlySpan`1");
                if (scalar == Type{Kind::String}) return {ro_span ? Kind::ReadOnlyStringSpan : Kind::StringSpan};
                if (scalar == Type{Kind::Object}) return {ro_span ? Kind::ReadOnlyObjectSpan : Kind::ObjectSpan};
                if (scalar == scalar_argument(Element::Char))
                    return {ro_span ? Kind::ReadOnlyCharSpan : Kind::CharSpan};
                if (scalar == scalar_argument(Element::Boolean))
                    return {ro_span ? Kind::ReadOnlyNumericSpan : Kind::NumericSpan, 2};
                if (scalar == Type{Kind::F32})
                    return {ro_span ? Kind::ReadOnlySingleSpan : Kind::SingleSpan};
                for (const auto& item : span_elements)
                    if (scalar == item.scalar) return item.span(ro_span);
                unsupported(start, "unsupported closed span element");
            }
            if ((local || type_operand) && element == Element::SzArray) {
                if (static_cast<Element>(read()) != Element::I4) break;
                if (runtime(module_, token, "GCHandle`1", array_handle::interop)) return array_handle::strong;
                if (runtime(module_, token, "PinnedGCHandle`1", array_handle::interop)) return array_handle::pinned;
                if (runtime(module_, token, "WeakGCHandle`1", array_handle::interop)) return array_handle::weak;
                break;
            }
            if (!function && (local || type_operand || closing || (definition && method_token)) &&
                runtime(module_, token, "Nullable`1") &&
                (element == Element::ValueType || element == Element::GenericInst ||
                 element == Element::MethodVar || element == Element::Var)) {
                Type payload;
                if (element == Element::ValueType) {
                    const auto option = named_token();
                    if ((local || type_operand) && (option >> 24) == 1 &&
                        json_tree::identity(module_, option & 0xffffffu) == json_tree::settings)
                        return {Kind::NullableJsonSettings};
                    if (!closing && enum_storage_tag(module_, option))
                        return {Kind::NullableNumeric, option};
                    if ((option >> 24) == 2) payload = module_.type(option);
                } else if (element == Element::GenericInst) {
                    payload = closed_value();
                } else {
                    payload = argument(element, true);
                }
                if (payload.kind != Kind::Struct) break;
                if ((payload.token >> 24) == 2 &&
                    byref_like_attribute(module_.image, module_.tables, payload.token, [](uint32_t) {})) {
                    throw ParseError{3, start, "Nullable cannot wrap a byref-like type"};
                }
                return {Kind::NullableStruct, payload.token};
            }
            if ((definition || local || type_operand) && element == Element::Boolean &&
                runtime(module_, token, "Nullable`1")) {
                return {Kind::NullableBool};
            }
            if ((local || type_operand) && element == Element::ValueType &&
                (runtime(module_, token, "Span`1") || runtime(module_, token, "ReadOnlySpan`1"))) {
                const auto arg = named_token();
                const bool ro = runtime(module_, token, "ReadOnlySpan`1");
                if (runtime(module_, arg, "Range")) return value_span_type(Kind::RangeValue, ro);
                if (runtime(module_, arg, "Decimal")) return value_span_type(Kind::Decimal, ro);
                if (!ro && runtime(module_, arg, "TimeSpan")) return value_span_type(Kind::TimeSpan, false);
                break;
            }
            if (element == Element::Object) {
                if (runtime(module_, token, "Memory`1")) return {Kind::ObjectMemory};
                if (runtime(module_, token, "ReadOnlyMemory`1")) return {Kind::ReadOnlyObjectMemory};
            }
            if (element == Element::Object || element == Element::String) {
                if (runtime(module_, token, "ReadOnlySpan`1")) {
                    return {element == Element::Object ? Kind::ReadOnlyObjectSpan : Kind::ReadOnlyStringSpan};
                }
                if (runtime(module_, token, "Span`1")) {
                    return {element == Element::Object ? Kind::ObjectSpan : Kind::StringSpan};
                }
            }
            if (element == Element::String && runtime(module_, token, "ArraySegment`1")) {
                return {Kind::StringSegment};
            }
            if (element == Element::Char) {
                if ((local || type_operand) && token >> 24 == 1 &&
                    module_.tables.string(module_.tables.get(1, token & rid_mask, 1)) == "SpanSplitEnumerator`1" &&
                    module_.tables.string(module_.tables.get(1, token & rid_mask, 2)).empty()) {
                    const auto parent = module_.tables.get(1, token & rid_mask, 0);
                    if ((parent & 3u) == 3 && assembly_type_ref(module_, parent >> 2, "MemoryExtensions", "System",
                                                               memory_identity)) {
                        return {Kind::SpanSplitEnumerator};
                    }
                }
                if (runtime(module_, token, "Memory`1")) return {Kind::CharMemory};
                if (runtime(module_, token, "ReadOnlyMemory`1")) return {Kind::ReadOnlyCharMemory};
                if (runtime(module_, token, "Span`1")) return {Kind::CharSpan};
                if (runtime(module_, token, "ReadOnlySpan`1")) return {Kind::ReadOnlyCharSpan};
                break;
            }
            if (element == Element::U1) {
                if (runtime(module_, token, "Memory`1")) return {Kind::ByteMemory};
                if (runtime(module_, token, "ReadOnlyMemory`1")) return {Kind::ReadOnlyByteMemory};
                if (runtime(module_, token, "ArraySegment`1")) return {Kind::ByteSegment};
                if (runtime(module_, token, "Span`1")) return {Kind::ByteSpan};
                if (runtime(module_, token, "ReadOnlySpan`1")) return {Kind::ReadOnlyByteSpan};
                break;
            }
            if ((local || type_operand || byref_field || (definition && !function)) &&
                numeric_span_array(static_cast<uint8_t>(element)) != Kind::Void) {
                const auto span_tag = static_cast<uint8_t>(element);
                if (runtime(module_, token, "Span`1")) return {Kind::NumericSpan, span_tag};
                if (runtime(module_, token, "ReadOnlySpan`1")) return {Kind::ReadOnlyNumericSpan, span_tag};
                break;
            }
            if ((local || type_operand || byref_field || (definition && !function)) && element == Element::R4) {
                if (runtime(module_, token, "Span`1")) return {Kind::SingleSpan};
                if (runtime(module_, token, "ReadOnlySpan`1")) return {Kind::ReadOnlySingleSpan};
                break;
            }
            if ((local || type_operand) && element == Element::I4 && token >> 24 == 1 &&
                module_.tables.string(module_.tables.get(1, token & rid_mask, 1)) == "Enumerator" &&
                module_.tables.string(module_.tables.get(1, token & rid_mask, 2)).empty()) {
                const auto parent = module_.tables.get(1, token & rid_mask, 0);
                if ((parent & 3u) == 3) {
                    const auto owner = 0x01000000u | (parent >> 2);
                    if (runtime(module_, owner, "ArraySegment`1")) return {Kind::SegmentEnumerator};
                    if (runtime(module_, owner, "Span`1")) return {Kind::SpanEnumerator};
                    if (runtime(module_, owner, "ReadOnlySpan`1")) return {Kind::ReadOnlySpanEnumerator};
                }
            }
            if ((local || type_operand || (definition && !function)) && element == Element::U4) {
                if (runtime(module_, token, "ReadOnlySpan`1")) return {Kind::ReadOnlySpan, 9};
                if (runtime(module_, token, "Span`1")) return {Kind::Span, 9};
            }
            if (element_type(element) != Type{Kind::I32}) break;
            if (runtime(module_, token, "ArraySegment`1")) return {Kind::Segment};
            if (element == Element::I4 && runtime(module_, token, "Nullable`1")) return {Kind::NullableInt};
            if (runtime(module_, token, "Memory`1")) return {Kind::Memory};
            if (runtime(module_, token, "ReadOnlyMemory`1")) return {Kind::ReadOnlyMemory};
            if (runtime(module_, token, "Span`1")) return {Kind::Span};
            if (runtime(module_, token, "ReadOnlySpan`1")) return {Kind::ReadOnlySpan};
            break;
        }
        default: break;
        }
        if (start < end_ && module_.image.bytes[start] == 0x15u &&
            (local || ((definition || closing) && !function) || type_operand)) {
            const auto& contracts = module_.classes;
            for (auto it = contracts.lower_bound(0x1b000001u);
                 it != contracts.end() && it->first >> 24 == 27; ++it) {
                if (!it->second.is_interface || it->second.generic) continue;
                if (!dynamic_variance::is_bcl_contract(module_, it->first)) continue;
                const auto blob = module_.tables.blob(module_.tables.get(27, it->first & rid_mask, 0));
                if (blob.size > end_ - start) continue;
                const auto* bytes = module_.image.bytes.data();
                if (std::equal(bytes + blob.offset, bytes + blob.offset + blob.size, bytes + start)) {
                    pos_ = start + blob.size;
                    return {Kind::Object, it->first};
                }
            }
        }
        unsupported(start, "unsupported typed slot");
    }

    const std::vector<Type>* tuple_arguments() const {
        if (local_static_spec || ((local || type_operand) && type_arguments && type_arguments->empty()))
            return method_arguments;
        return nullptr;
    }

    bool tuple_owner(uint32_t token, uint32_t arity, bool value) const {
        if (!arity || arity > 8) return false;
        char name[] = "ValueTuple`1";
        name[sizeof(name) - 2] = static_cast<char>('0' + arity);
        return runtime(module_, token, name + (value ? 0 : 5));
    }

    Type tuple(size_t start, Element tag_kind, uint32_t arity) {
        const bool value = tag_kind == Element::ValueType;
        // An eighth type argument is a nested Rest of the same family.
        // Bound the total to three groups and never mix pointer-width pairs.
        for (uint32_t count = 0; count < 21; count += 7) {
            for (uint32_t i = 0; i < arity && i < 7; ++i) {
                const auto tag = static_cast<Element>(read());
                if (local && value && !count && arity == 2 && !i && tag == Element::ValueType) {
                    // The other supported tuple shapes contain only primitive tags.
                    const auto first = named_token();
                    const auto vector = geometry_pair::element(module_, first);
                    if (vector.kind != Kind::Void) {
                        if (static_cast<Element>(read()) != Element::ValueType ||
                            geometry_pair::element(module_, named_token()) != vector)
                            unsupported(start, "mixed geometry tuple");
                        return geometry_pair::pair(vector);
                    }
                    for (const bool sign : {true, false}) {
                        if ((first >> 24) != 1 || !wide_members::owner(module_, first & 0xffffffu, sign)) continue;
                        if (static_cast<Element>(read()) != Element::ValueType) unsupported(start, "mixed wide tuple");
                        const auto rhs = named_token();
                        if ((rhs >> 24) != 1 || !wide_members::owner(module_, rhs & 0xffffffu, sign))
                            unsupported(start, "mixed wide tuple");
                        return wide_members::pair(sign);
                    }
                    if ((first >> 24) == 1 && runtime(module_, first, "Half")) {
                        if (static_cast<Element>(read()) != Element::ValueType || !runtime(module_, named_token(), "Half"))
                            unsupported(start, "mixed Half tuple");
                        return {Kind::NativePair, 0x101};
                    }
                    if ((first >> 24) == 1 && big_integer::identity(module_, first & 0xffffffu)) {
                        if (static_cast<Element>(read()) != Element::ValueType) unsupported(start, "mixed integer tuple");
                        const auto rhs = named_token();
                        if ((rhs >> 24) != 1 || !big_integer::identity(module_, rhs & 0xffffffu))
                            unsupported(start, "mixed integer tuple");
                        return {Kind::NativePair, big_integer::pair_tag};
                    }
                    if ((first >> 24) != 1 || !nfloat_ref(module_, first & 0xffffffu) ||
                        static_cast<Element>(read()) != Element::ValueType) unsupported(start, "mixed numeric tuple");
                    const auto second = named_token();
                    if ((second >> 24) != 1 || !nfloat_ref(module_, second & 0xffffffu))
                        unsupported(start, "mixed numeric tuple");
                    return {Kind::NativePair, nfloat_tag};
                }
                if (local && value && !count && arity == 2 && !i &&
                    (tag == Element::NativeInt || tag == Element::NativeUInt ||
                     (tag >= Element::I1 && tag <= Element::U2) || (tag >= Element::U4 && tag <= Element::R8))) {
                    if (static_cast<Element>(read()) != tag) unsupported(start, "mixed numeric tuple");
                    return {Kind::NativePair, static_cast<uint32_t>(tag)};
                }
                if (local && value && !count && arity == 2 && !i && tag == Element::MethodVar) {
                    const auto first = argument(tag);
                    if (static_cast<Element>(read()) != Element::MethodVar || argument(tag) != first)
                        unsupported(start, "mixed generic pair");
                    if (first == Type{Kind::I32}) return {Kind::ValueTuple, 2};
                    if (first.kind == Kind::F32) return {Kind::NativePair, 12};
                    if (first.kind == Kind::F64) return {Kind::NativePair, 13};
                    unsupported(start, "unsupported generic pair");
                }
                if (tag != Element::I4) unsupported(start, "tuple requires Int32 type arguments");
            }
            if (arity < 8) return {value ? Kind::ValueTuple : Kind::Tuple, count + arity};
            if (static_cast<Element>(read()) != Element::GenericInst ||
                static_cast<Element>(read()) != tag_kind) break;
            const auto owner = named_token();
            arity = compressed();
            if (!tuple_owner(owner, arity, value)) break;
        }
        unsupported(start, "unsupported tuple rest or tuple longer than 21 items");
    }

    std::vector<Type> list(uint32_t count, bool delegate_ctor = false) {
        if (count > slot_limit) throw ParseError{7, pos_, "typed slot limit"};
        std::vector<Type> result;
        result.reserve(count);
        for (uint32_t i = 0; i < count; ++i) {
            // Direct MethodDef parameter only. A return value, nested type,
            // external member, byref or array must still use the normal rules.
            if (definition && method_token && !delegate_ctor && !closing) {
                Shape sig(module_, {pos_, end_ - pos_});
                const auto flow = ambient::take_flow_reference(sig);
                if (flow.kind != Kind::Void) {
                    pos_ = end_ - sig.remaining();
                    result.push_back(flow);
                    continue;
                }
            }
            result.push_back(slot(false, delegate_ctor && i == 1 && result[0] == Type{Kind::Object}));
        }
        finish();
        return result;
    }

    bool local = false;
    bool closing = false;
    bool local_static_spec = false;
    bool closed_static = false;
    bool definition = false;
    bool static_field = false;
    bool byref_field = false;
    uint32_t method_token = 0;
    bool type_operand = false;
    bool struct_arrays = false;
    const AsyncScalar* async_signature = nullptr;
    const std::vector<Type>* type_arguments = nullptr;
    const std::vector<Type>* method_arguments = nullptr;

private:
    Type task_shape(Element tag, uint32_t token) {
        const bool value = tag == Element::ValueType;
        if (!value && tag != Element::Class) return {};
        constexpr std::string_view tasks = "System.Threading.Tasks";
        constexpr std::string_view compiler = "System.Runtime.CompilerServices";
        if (!value && local && (token >> 24) == 1) {
            const auto ambient_type = ambient::generic(module_, token & 0xffffff);
            if (ambient_type.kind != Kind::Void) {
                if (static_cast<Element>(read()) != Element::I4) unsupported(pos_ - 1, "requires Int32 local");
                return ambient_type;
            }
        }
        if (!value && runtime(module_, token, "TaskFactory`1", tasks)) {
            if (static_cast<Element>(read()) != Element::I4) unsupported(pos_ - 1, "requires TaskFactory<Int32>");
            return {Kind::TaskService, 4};
        }
        if (value && (runtime(module_, token, "ValueTask`1", tasks) ||
                      runtime(module_, token, "ValueTaskAwaiter`1", compiler))) {
            const auto* family = async_scalar(read());
            if (!family) unsupported(pos_ - 1, "requires ValueTask<Int32> or ValueTask<Boolean>");
            return runtime(module_, token, "ValueTask`1", tasks) ? family->value : family->value_awaiter;
        }
        if (!(value ? runtime(module_, token, "TaskAwaiter`1", compiler) :
                      runtime(module_, token, "Task`1", tasks))) return {};
        const auto kind = value ? Kind::TaskAwaiter : Kind::TaskValue;
        const auto item = static_cast<Element>(read());
        if (const auto* family = async_scalar(static_cast<uint8_t>(item)))
            return value ? family->task_awaiter : family->task;
        if (item == Element::Class && runtime(module_, named_token(), "Task", tasks)) {
            return {kind, value ? 5u : 4u};
        }
        if (item == Element::SzArray && static_cast<Element>(read()) == Element::I4) {
            return {kind, value ? 4u : 3u};
        }
        // One bounded nesting level covers WhenAny(Task<int>, Task<int>).
        if (item == Element::GenericInst && static_cast<Element>(read()) == Element::Class &&
            runtime(module_, named_token(), "Task`1", tasks) && compressed() == 1 &&
            static_cast<Element>(read()) == Element::I4) return {kind, 2};
        unsupported(pos_ - 1, "unsupported task argument");
    }

    Type named(Element tag, size_t start, bool result_slot = false, bool method_slot = false,
               bool closed_slot = false) {
        const auto token = named_token();
        if (local || type_operand) {
            if (tag == Element::ValueType && byte_sequence::owner(module_, token) == byte_sequence::position)
                return byte_sequence::position;
            if (tag == Element::Class && runtime(module_, token, "Enum")) return {Kind::Object};
        }
        if (local || type_operand || method_slot) {
            const auto storage = enum_storage_tag(module_, token);
            if (storage && (method_slot || local || storage == 8)) {
                if (tag != Element::ValueType) throw ParseError{3, start, "enum requires a value type"};
                return {storage >= 10 ? Kind::I64 : Kind::I32, token};
            }
        }
        if ((local || definition) && tag == Element::ValueType && (token >> 24) == 1 &&
            assembly_type_ref(module_, token & 0xffffffu, "RegexOptions", regex_bcl::domain, regex_bcl::identity))
            return {Kind::I32};
        // These framework enums have Int32 storage in locals and MethodDef
        // parameters or results. MemberRefs retain their full signatures.
        if (definition && method_token && method_slot && tag == Element::ValueType &&
            (runtime(module_, token, "DateTimeKind") || runtime(module_, token, "MidpointRounding")))
            return {Kind::I32};
        // Preserve the identity check before projecting the enum to its underlying slot.
        if (local && tag == Element::ValueType &&
            (metadata_handle::local_enum(module_, token) ||
             ((token >> 24) == 1 &&
              (metadata_handle::reference(module_, token & 0xffffffu, "MetadataReaderOptions") ||
               metadata_handle::reference(module_, token & 0xffffffu, "MetadataKind") ||
               metadata_handle::reference(module_, token & 0xffffffu, "SignatureTypeKind"))) ||
             literal_enum_type(module_, token) || runtime(module_, token, "TaskStatus", "System.Threading.Tasks") ||
             runtime(module_, token, "DateTimeKind") || runtime(module_, token, "DayOfWeek") ||
             runtime(module_, token, "MidpointRounding") ||
             ((token >> 24) == 1 && component_model::enumeration(module_, token & 0xffffff)) ||
             ((token >> 24) == 1 && access_model::flag_type(module_, token & 0xffffff)) ||
             json_dom::enum_type(module_, token) ||
             (token >> 24 == 1 && json_dom::named(module_, token & 0xffffffu, "JsonTokenType")) ||
             ((token >> 24) == 1 && cert_data::flag_type(module_, token & 0xffffff)) ||
             runtime(module_, token, "UriComponents") || runtime(module_, token, "UriFormat") ||
             runtime(module_, token, "UriHostNameType") ||
             runtime(module_, token, "TaskContinuationOptions", "System.Threading.Tasks") ||
             runtime(module_, token, "NormalizationForm", "System.Text") ||
             runtime(module_, token, "CompareOptions", "System.Globalization"))) {
            return {Kind::I32};
        }
        // Conditional expressions can spill an explicit interface receiver.
        // Keep its exact TypeRef so the verifier can track every incoming box.
        if (local && tag == Element::Class &&
            (runtime(module_, token, "IConvertible") || runtime(module_, token, "IUtf8SpanFormattable") ||
             runtime(module_, token, "ISpanFormattable") || runtime(module_, token, "IComparable"))) return {Kind::Object, token};
        // Keep the interface distinct from either concrete provider across
        // locals, MethodDefs and closed local methods. Framework overrides
        // retain the receiver contract selected by their existing binder.
        if (tag == Element::Class && runtime(module_, token, "IFormatProvider")) {
            if (!result_slot && method_token && format_override(module_, method_token)) return {Kind::InvariantCulture};
            if (local || method_slot || closed_slot) {
                Shape shape(module_, {start, pos_ - start});
                if (shape.take({0x12}) && shape.runtime("IFormatProvider") && shape.end()) return number_provider;
            }
        }
        const auto result = module_.type(token);
        if (result.kind == Kind::StandardFormat) {
            if (tag != Element::ValueType || (!local && !type_operand))
                unsupported(start, "expected local StandardFormat value");
            return result;
        }
        if (result.kind == Kind::VoidType || result.kind == Kind::LiteralOwner || result.kind == Kind::U64 ||
            (result.kind == Kind::Object && runtime(module_, token, "ICustomFormatter"))) {
            unsupported(start, "type handle is not a storage type");
        }
        if (result == root_bind::dependent || result == root_bind::untyped) {
            if (local && (tag == Element::ValueType) == (result == root_bind::dependent)) return result;
            // FieldDef storage is validated separately in Module::field.
            // Do not project these descriptors across external calls.
            if (result == root_bind::untyped && definition && method_token && tag == Element::Class)
                return result;
            unsupported(start, "root wrapper requires a local slot or a managed weak reference");
        }
        const bool value = result.kind == Kind::I32 || result.kind == Kind::FieldHandle ||
            result.kind == Kind::BitVector || result.kind == Kind::BitSection ||
            result.kind == Kind::SqlScalar ||
            result.kind == Kind::LegacyEntry ||
            result.kind == Kind::Decimal || result.kind == Kind::TimeSpan || result.kind == Kind::OSPlatform ||
            result.kind == Kind::ComplexValue ||
            result.kind == Kind::TraceValue ||
            result.kind == Kind::BigValue ||
            result.kind == Kind::ColorValue || result.kind == Kind::GeometryValue ||
            result.kind == Kind::IPNetwork ||
            result.kind == Kind::InteropValue ||
            result.kind == Kind::SymbolValue ||
            result.kind == Kind::MetadataValue ||
            json_dom::value_type(result) ||
            result.kind == Kind::JsonNodeSettings ||
            json_scan::value_type(result) ||
            result.kind == Kind::JsonOptions || result.kind == Kind::JsonText ||
            result.kind == Kind::EmitCode || result.kind == Kind::GuidValue ||
            result.kind == Kind::HashCode ||
            result.kind == Kind::ZoneTransition ||
            result.kind == Kind::DateOnly || result.kind == Kind::TimeOnly ||
            result.kind == Kind::AsyncBuilder ||
            result.kind == Kind::DateTime || result.kind == Kind::DateTimeOffset || result.kind == Kind::TaskAwaiter ||
            (result.kind == Kind::AsyncMachine && !async_machine_class(module_, result.token)) ||
            result.kind == Kind::ConfiguredTask || result.kind == Kind::ConfiguredAwaiter ||
            result.kind == Kind::ValueTaskInt ||
            result.kind == Kind::MemoryReport || result.kind == Kind::GenerationRecord ||
            result.kind == Kind::MemoryHandle || result.kind == Kind::GCHandle ||
            result.kind == Kind::MethodHandle || result.kind == Kind::ModuleHandle ||
            result.kind == Kind::ReflectionScope || result.kind == Kind::CancelToken ||
            result.kind == Kind::AmbientValue ||
                           result.kind == Kind::SpinValue || result.kind == Kind::LockCookie ||
                           result.kind == Kind::LockScope || result.kind == Kind::WaitOptions ||
            result.kind == Kind::StreamingContext || result.kind == Kind::ChunkEnumerator ||
            result.kind == Kind::ArgIterator || result.kind == Kind::ArgumentHandle ||
            result.kind == Kind::StringRuneEnumerator || result.kind == Kind::SpanRuneEnumerator ||
            regex_bcl::cursor(result.kind) ||
            result.kind == Kind::SpanLineEnumerator || result.kind == Kind::WriteHandler ||
            result.kind == Kind::NFloatBits || result.kind == Kind::HalfBits ||
            result.kind == Kind::Int128Bits || result.kind == Kind::UInt128Bits ||
            result.kind == Kind::Interpolated || result.kind == Kind::AppendHandler ||
            result.kind == Kind::Struct || result.kind == Kind::InlineBuffer || result.kind == Kind::Rune ||
            result.kind == Kind::ValueTuple || result.kind == Kind::IndexValue ||
            result.kind == Kind::RangeValue || wide_number(result.kind);
        if (value != (tag == Element::ValueType)) {
            throw ParseError{3, start, "class/value type mismatch"};
        }
        // Local calls share the invocation stream pool. Only in-image method
        // frames can pass a stream back, never fields or host ABI entries.
        if (definition && (result == io_record::memory_stream || result == io_record::stream_type ||
            (!result_slot && (result == io_record::buffered_stream || io_record::compression_type(result))))) return result;
        if (result == global_text::info || result == global_text::iterator || result == global_text::mapping) {
            if (local || (definition && !result_slot)) return result;
            unsupported(start, "global text object requires an invocation-local handle");
        }
        if (result.kind == Kind::WebEncoder) {
            if (local || (definition && !result_slot)) return result;
            unsupported(start, "web encoder requires an invocation-local handle");
        }
        // In-image content arguments borrow the same body and stream tables.
        if (definition && !result_slot && result.kind == Kind::IoRecord &&
            network_option::http_content(result.token)) return result;
        if (result.kind == Kind::IoRecord && !local) unsupported(start, "I/O record requires local");
        if (result.kind == Kind::MaskedText && !local) unsupported(start, "masked text requires local");
        if ((result.kind == Kind::TypeConverter || result.kind == Kind::ConverterValues) && !local) unsupported(start, "converter requires local");
        if (result.kind == Kind::VbCollection && !local) unsupported(start, "VB collection requires local");
        if (result.kind == Kind::BasicError && !local) unsupported(start, "VB error requires a local");
        if (result.kind == Kind::DesignCommand && !local) unsupported(start, "command ID requires local");
        if (result.kind == Kind::InteropWrapper && !local) unsupported(start, "interop wrapper requires local");
        if (result.kind == Kind::SqlScalar && !local && !type_operand) unsupported(start, "SQL scalar requires local");
        if (result.kind == Kind::Attribute && !local) unsupported(start, "attribute requires local");
        if (result.kind == Kind::BufferCursor) unsupported(start, "sequence position requires value local");
        if (regex_bcl::cursor(result.kind)) {
            if (!local) unsupported(start, "regular expression cursors require a local slot");
            return result;
        }
        if (result.kind == Kind::RegexReference) {
            if (definition || local) return result;
            unsupported(start, "regular expression handle cannot be persisted");
        }
        if (result.kind == Kind::CalendarReference && !local) unsupported(start, "calendar requires local");
        if (result.kind == Kind::ClaimsReference && !local) unsupported(start, "claim record requires local");
        if ((result.kind == Kind::AmbientReference || result.kind == Kind::AmbientValue) && !local)
            unsupported(start, "execution context requires local");
        if (result.kind == Kind::DesignService && !local) unsupported(start, "component model requires local");
        if (result.kind == Kind::Validation && !local) unsupported(start, "validation requires local");
        if (result.kind == Kind::RuleData && !local) unsupported(start, "rule data requires local");
        if ((result.kind == Kind::LegacyDaylight || result.kind == Kind::LegacyZone) && !local)
            unsupported(start, "legacy time zone requires local");
        if (result.kind == Kind::CertificateData && !local) unsupported(start, "certificate data requires local");
        if (result.kind == Kind::DateFormatInfo && !local) unsupported(start, "date format requires local");
        if (result.kind == Kind::DateZoneInfo && !local) unsupported(start, "time zone requires local");
        if ((result.kind == Kind::ZoneRule || result.kind == Kind::ZoneTransition) && !local)
            unsupported(start, "time zone rule requires local");
        // A Thread is a stable VM identity, unlike invocation-local lock
        // handles. Only a direct, non-generic MethodDef can pass it on.
        if (result == Type{Kind::SyncPrimitive, sync_primitive::ActiveThread} &&
            tag == Element::Class && method_slot && !closing && !method_arguments && !type_arguments)
            return result;
        if (result == Type{Kind::Stopwatch} &&
            tag == Element::Class && (local || type_operand ||
            (method_slot && !closing && !method_arguments && !type_arguments)))
            return result;
        if (result.kind == Kind::Stopwatch && !local && !type_operand)
            unsupported(start, "Stopwatch requires local or direct method slot");
        if (definition && !result_slot && method_token && result == Type{Kind::SyncPrimitive, sync_primitive::Barrier}) {
            const auto row = method_token & rid_mask;
            Shape callback(module_, module_.tables.blob(module_.tables.get(6, row, 4)));
            uint32_t target = 0;
            if ((callback.take({0x20, 1, 1, 0x12}) || callback.take({0, 1, 1, 0x12})) &&
                callback.type_ref(target) && target == token && callback.end()) return result;
        }
        if (result.kind == Kind::SyncPrimitive && !local) unsupported(start, "synchronization requires local");
        if (result.kind == Kind::SpinValue && !local) unsupported(start, "spin value requires local");
        if (result.kind == Kind::LockCookie && !local) unsupported(start, "lock cookie requires local");
        if ((result.kind == Kind::LockScope || result.kind == Kind::WaitOptions) && !local)
            unsupported(start, "synchronization value requires local");
        if (result.kind == Kind::XmlSettings && !local) unsupported(start, "XML settings require local");
        if (!local && (result.kind == Kind::SqlByteBuffer || result.kind == Kind::SqlCharBuffer))
            unsupported(start, "SQL buffer requires local");
        if (result.kind == Kind::DataContainer && !local) unsupported(start, "data container requires local");
        if (result.kind == Kind::DbCommon && !local) unsupported(start, "data options require local");
        if (result.kind == Kind::ProcessStartInfo && !local) unsupported(start, "process start info requires local");
        // Restrict the event signatures to actual MethodDef slots. A projected
        // runtime handle cannot be used as a storage type in the image.
        if (definition && !result_slot && (result.kind == Kind::SerializationInfo ||
            result.kind == Kind::StreamingContext || result.kind == Kind::FormatterConverter ||
            result.kind == Kind::ComponentEvent || result.kind == Kind::SafeSerializationEvent)) return result;
        // Readers retain a frame block ID. No field, argument or return
        // signature may carry it beyond the allocating method.
        if (symbols::frame_only(result) && !local)
            unsupported(start, "metadata reader requires a local slot");
        // Stream and cursor identities are local to the current invocation.
        if (codec_stream_kind(result.kind)) {
            if (definition || local) return result;
            unsupported(start, "codec handle cannot be persisted");
        }
        if (definition && (result.kind == Kind::StrongBox || result.kind == Kind::TimeSpan ||
                           result.kind == Kind::DateTime || result.kind == Kind::DateTimeOffset ||
                           result.kind == Kind::DateOnly || result.kind == Kind::TimeOnly ||
                           result.kind == Kind::ComplexValue ||
                           result.kind == Kind::TraceValue ||
                           result.kind == Kind::BigValue ||
                           result.kind == Kind::ColorValue || result.kind == Kind::GeometryValue ||
                           result.kind == Kind::InteropValue ||
                           result.kind == Kind::SymbolValue || result.kind == Kind::SymbolBuilder ||
                           result.kind == Kind::MetadataValue ||
                           json_dom::value_type(result) ||
                           result.kind == Kind::JsonNodeSettings ||
                           (result.kind != Kind::JsonReader && json_scan::value_type(result)) ||
                           result.kind == Kind::JsonOptions || result.kind == Kind::JsonText ||
                           result.kind == Kind::EmitCode || result.kind == Kind::GuidValue ||
                           result.kind == Kind::HashCode || result.kind == Kind::Encoding ||
                           result.kind == Kind::EncoderFallback || result.kind == Kind::DecoderFallback ||
                           result.kind == Kind::UnicodeRange ||
                           result.kind == Kind::Uri || result.kind == Kind::RandomValue ||
                           result.kind == Kind::CancelSource)) return result;
        if (result.kind == Kind::Object && tag == Element::Class && (local || (definition && method_token)) &&
            (runtime(module_, token, "ICloneable") || handle_base(module_, token) != HandleBase::None ||
             wrapper_kind(module_, token) != WrapperKind::None))
            return result;
        if (closing && tag == Element::Class && (result == Type{Kind::SystemArray} ||
            (result_slot && result == Type{Kind::RuntimeType} && runtime(module_, token, "Type")))) return result;
        if (definition && result_slot && result == Type{Kind::ValueTaskInt, 1}) return result;
        // A local MethodDef may pass Index or Range by value without
        // dereferencing the span that will eventually consume it. Preserve
        // the encoded endpoints, including both from-end bits.
        if (method_slot && tag == Element::ValueType &&
            ((result == Type{Kind::IndexValue} && runtime(module_, token, "Index")) ||
             (result == Type{Kind::RangeValue} && runtime(module_, token, "Range")))) return result;
        // A by-value numeric argument has the same immutable payload as
        // its local. Check the exact framework TypeRef before dropping it.
        if ((closed_slot || method_slot) && tag == Element::ValueType &&
            (result == Type{Kind::HalfBits} || result == Type{Kind::Int128Bits} ||
             result == Type{Kind::UInt128Bits}) &&
            named_numeric_argument(module_, token) == Type{result.kind, token}) return result;
        if (async_signature && !result_slot && tag == Element::Class && result == Type{Kind::TaskValue})
            return result;
        if (definition && tag == Element::Class) {
            if (method_token && result == Type{Kind::SystemArray}) return result;
            // A module ID is stable across direct frames in the same image.
            // Fields, callback signatures and generic substitutions stay out.
            if (method_slot && !closing && !method_arguments && !type_arguments &&
                result == Type{Kind::RuntimeModule} && runtime(module_, token, "Module", "System.Reflection"))
                return result;
            // The caller and a local helper share runtime type identities.
            if (method_token && (result_slot || (method_slot && !closing && !method_arguments && !type_arguments)) &&
                result == Type{Kind::RuntimeType} &&
                runtime(module_, token, "Type")) return result;
            // A dispatch handle indexes the invocation-wide exception table.
            // Only direct MethodDef slots may pass it between managed frames.
            if (method_token && result == Type{Kind::ExceptionDispatch}) return result;
            if (!result_slot && result == Type{Kind::TaskSource, 1}) return result;
            if (result == apm_result || (!result_slot && result == apm_callback)) return result;
            if (result == Type{Kind::TaskValue}) return result;
            if (result == dynamic_detail::meta) return result;
            if ((result.kind == Kind::UnhandledEvent || result.kind == Kind::ExceptionEvent) && !result_slot) return result;
            if (result.kind == Kind::AssemblyContext) {
                const bool assembly = runtime(module_, token, "Assembly", "System.Reflection");
                // Direct MethodDef arguments hold the same image-relative
                // Assembly ID as a local. Delegate binding still verifies the
                // complete callback signature and the declaring TypeRef.
                if (assembly == result_slot || (assembly && method_token)) return result;
            }
        }
        if (!local && !type_operand && (result.kind == Kind::FieldInfo || member_query::local(result) ||
            result.kind == Kind::RuntimeType || result.kind == Kind::InvariantCulture ||
            result.kind == Kind::CompareInfo || result.kind == Kind::ChunkEnumerator ||
            result.kind == Kind::TimeSpan || result.kind == Kind::CancelSource || result == pinnable_type ||
            result.kind == Kind::TraceListeners || result.kind == Kind::DateTime || result.kind == Kind::DateTimeOffset || result.kind == Kind::AsyncMachine ||
            result.kind == Kind::OSPlatform || result.kind == Kind::UriBuilder ||
            result.kind == Kind::ComplexValue ||
            result.kind == Kind::TraceValue ||
            result.kind == Kind::BigValue ||
            result.kind == Kind::ColorValue || result.kind == Kind::GeometryValue ||
            result.kind == Kind::InteropValue ||
            result.kind == Kind::SymbolValue || result.kind == Kind::SymbolBuilder ||
            result.kind == Kind::MetadataValue || result.kind == Kind::MetadataComparer ||
            json_dom::value_type(result) ||
            result.kind == Kind::JsonNodeSettings ||
            json_scan::value_type(result) ||
            result.kind == Kind::JsonOptions || result.kind == Kind::JsonText ||
            result.kind == Kind::EmitCode || result.kind == Kind::DateOnly ||
            result.kind == Kind::TimeOnly || result.kind == Kind::GuidValue ||
            result.kind == Kind::HashCode ||
            endpoint_kind(result.kind) || result.kind == Kind::IPAddress || result.kind == Kind::HttpMethod ||
            result.kind == Kind::SocketAddress || result.kind == Kind::IPNetwork ||
            result.kind == Kind::PhysicalAddress ||
            result.kind == Kind::JsonDoc ||
            result.kind == Kind::JsonNaming ||
            json_tree::valid(result) ||
            result.kind == Kind::JsonWriter ||
            result.kind == Kind::EncoderFallback || result.kind == Kind::DecoderFallback ||
            result.kind == Kind::Encoding || result.kind == Kind::UnicodeRange ||
            result.kind == Kind::TaskSource || result.kind == Kind::TaskService ||
            result.kind == Kind::AsyncBuilder ||
            result.kind == Kind::TaskValue || result.kind == Kind::TaskAwaiter || result.kind == Kind::Uri ||
            result.kind == Kind::RandomValue ||
            result.kind == Kind::ConfiguredTask || result.kind == Kind::ConfiguredAwaiter ||
            result.kind == Kind::ValueTaskInt ||
            result.kind == Kind::MemoryReport || result.kind == Kind::GenerationRecord ||
            result.kind == Kind::MemoryHandle || result.kind == Kind::GCHandle || result.kind == Kind::StrongBox ||
            result.kind == Kind::ModuleHandle || result.kind == Kind::MethodHandle || result.kind == Kind::RuntimeModule ||
            result.kind == Kind::ArgIterator || result.kind == Kind::ArgumentHandle ||
            result.kind == Kind::SerializationInfo || result.kind == Kind::StreamingContext ||
            result.kind == Kind::FormatterConverter || result.kind == Kind::ComponentEvent ||
            result.kind == Kind::SafeSerializationEvent ||
            (result.kind == Kind::Object && (dynamic_detail::named(module_, token, "DynamicObject") ||
                                             handle_base(module_, token) != HandleBase::None ||
                                             trace_listener_type(module_, token))) ||
            result.kind == Kind::MethodInfo ||
            result.kind == Kind::ArrayEnumerator || result.kind == Kind::SystemArray ||
            result.kind == Kind::StringRuneEnumerator || result.kind == Kind::SpanRuneEnumerator ||
            result.kind == Kind::SpanLineEnumerator || result.kind == Kind::CharEnumerator ||
            result.kind == Kind::WriteHandler || result.kind == Kind::ITuple ||
            result.kind == Kind::ExceptionData || result.kind == Kind::ExceptionMethod ||
            result.kind == Kind::CancelToken ||
            result.kind == Kind::AsyncResult || result.kind == Kind::ReflectionScope ||
            result.kind == Kind::AssemblyContext || result.kind == Kind::DynamicHandle ||
            result.kind == Kind::NFloatBits || result.kind == Kind::HalfBits ||
            result.kind == Kind::Int128Bits || result.kind == Kind::UInt128Bits ||
            result.kind == Kind::ExceptionDispatch || result.kind == Kind::ExceptionEvent ||
            result.kind == Kind::UnhandledEvent || result.kind == Kind::Interpolated || result.kind == Kind::AppendHandler ||
            result.kind == Kind::AppDomain || result.kind == Kind::ValueTuple ||
            result.kind == Kind::IndexValue || result.kind == Kind::RangeValue)) {
            unsupported(start, "unsupported type outside a local slot");
        }
        return result;
    }

    metadata::TypeNode projected_argument(bool allow_vector, bool allow_instance = false) {
        const auto offset = pos_;
        metadata::TypeNode node{};
        node.kind = static_cast<Element>(read());
        if (node.kind == Element::Var || node.kind == Element::MethodVar) {
            // Resolve both parameter scopes before checking the target's constraints.
            node = generic_argument_node(module_, argument(node.kind));
        } else if (node.kind == Element::Class) {
            node.type_token = named_token();
        } else if (allow_instance && node.kind == Element::GenericInst) {
            if (read() != static_cast<uint8_t>(Element::Class)) return {};
            auto& head = node.children.emplace_back();
            head.kind = Element::Class;
            head.type_token = named_token();
            if (compressed() != 1) return {};
            node.children.push_back(projected_argument(true));
        } else if (allow_vector && node.kind == Element::SzArray) {
            node.children.push_back(projected_argument(false));
        }
        node.file_offset = offset;
        return node;
    }

    Type user_inline_buffer() {
        const auto saved = pos_;
        if (pos_ < end_ && read() == static_cast<uint8_t>(Element::ValueType)) {
            const auto coded = compressed();
            if (!(coded & 3u) && (coded >> 2) && (coded >> 2) <= module_.tables.count(2) && compressed() == 1) {
                const uint32_t def = 0x02000000u | (coded >> 2);
                user_inline_array::Info info{};
                if (user_inline_array::inspect(module_, def, info)) {
                    if (!info.generic) {
                        throw ParseError{3, saved, "non-generic InlineArray instantiated"};
                    }
                    const auto elem = static_cast<Element>(read());
                    uint8_t tag = static_cast<uint8_t>(elem);
                    if (elem == Element::Var || elem == Element::MethodVar) {
                        const auto sub = argument(elem);
                        if (sub == Type{Kind::I32}) tag = 8;
                        else if (sub == Type{Kind::I64}) tag = 10;
                        else if (sub == Type{Kind::F32}) tag = 12;
                        else if (sub == Type{Kind::F64}) tag = 13;
                        else if (sub == Type{Kind::String}) tag = 14;
                        else if (sub == Type{Kind::Object}) tag = 28;
                        else unsupported(saved, "unsupported generic InlineArray argument");
                    }
                    if (!user_inline_array::supported_element_tag(tag)) {
                        unsupported(saved, "unsupported generic InlineArray element type");
                    }
                    return {Kind::InlineBuffer, user_inline_array::encode_token(def, tag)};
                }
            }
        }
        pos_ = saved;
        return {};
    }

    // The generic value layout keeps the exact element tag even where several
    // primitive arguments share an evaluation-stack type. The verifier checks
    // the complete owner against the registered images before use.
    Type closed_value() {
        const auto saved = pos_;
        if (read() == static_cast<uint8_t>(Element::ValueType)) {
            const auto coded = compressed();
            if (!(coded & 3u) && (coded >> 2)) {
                const auto rid = coded >> 2;
                const auto arity = compressed();
                if (arity == 1 && rid <= closed_rid_mask) {
                    const auto item = projected_argument(false);
                    if (closed_argument(static_cast<uint32_t>(item.kind)) && item.children.empty()) {
                        metadata::TypeNode node{};
                        node.kind = Element::GenericInst;
                        node.file_offset = saved;
                        auto& head = node.children.emplace_back();
                        head.kind = Element::ValueType;
                        head.type_token = 0x02000000u | rid;
                        node.children.push_back(item);
                        return generic_argument_type(module_, node);
                    }
                } else if (arity == 2 && rid <= closed_pair_rid_mask) {
                    const auto a0 = projected_argument(true);
                    const auto a1 = projected_argument(true);
                    if (closed_pair_arg_code(a0) && closed_pair_arg_code(a1)) {
                        metadata::TypeNode node{};
                        node.kind = Element::GenericInst;
                        node.file_offset = saved;
                        auto& head = node.children.emplace_back();
                        head.kind = Element::ValueType;
                        head.type_token = 0x02000000u | rid;
                        node.children.push_back(a0);
                        node.children.push_back(a1);
                        return generic_argument_type(module_, node);
                    }
                }
            }
        }
        pos_ = saved;
        return {};
    }

    Type closed_reference() {
        Shape probe(module_, {pos_, end_ - pos_});
        const auto instance = imported_instance(probe);
        if (instance.key && module_.classes.count(instance.key)) {
            pos_ = end_ - probe.remaining();
            return {Kind::Object, instance.key};
        }
        auto pair_shape = probe;
        uint32_t pair_owner = 0;
        std::vector<Type> types;
        if (pair_shape.take({0x12}) && pair_shape.type_def(pair_owner) && read_imported_pair(pair_shape, types)) {
            const auto projected = derived_type(module_, pair_owner, types);
            if (projected != Type{}) {
                pos_ = end_ - pair_shape.remaining();
                return projected;
            }
        }
        const auto saved = pos_;
        if (read() == static_cast<uint8_t>(Element::Class)) {
            const auto owner = named_token();
            if ((owner >> 24) == 2 && (owner & rid_mask) <= closed_rid_mask && compressed() == 1) {
                const auto node = projected_argument(true, true);
                if (node.kind == Element::I4 || node.kind == Element::String) {
                    const auto type = derived_type(module_, owner, {generic_argument_type(module_, node)});
                    if (type != Type{}) return type;
                }
                if (const auto payload = closed_payload(module_, owner, node)) {
                    const Type item{Kind::TypeHandle, closed_tag | payload};
                    if (closed_reference_vector(module_, item) != Type{}) {
                        validate_local_type(module_, owner, {node});
                        return {Kind::Object, item.token};
                    }
                }
            }
        }
        pos_ = saved;
        return {};
    }

    uint16_t kvp_element(int depth = 0) {
        if (depth > 3 || pos_ >= end_) return 0;
        const auto tag = static_cast<Element>(read());
        if (tag == Element::Var || tag == Element::MethodVar) {
            const auto index = compressed();
            const auto* args = tag == Element::Var ? type_arguments : method_arguments;
            if (!args || index >= args->size()) return 0;
            return kvp_slot::encode_type(module_, (*args)[index]);
        }
        const auto raw = static_cast<uint16_t>(tag);
        if (kvp_slot::is_primitive_code(raw)) return raw;
        if (tag == Element::SzArray) {
            if (pos_ >= end_) return 0;
            const auto elem = static_cast<Element>(read());
            if (elem == Element::Class || elem == Element::ValueType) {
                const auto def = named_token();
                const uint32_t rid = def & rid_mask;
                if ((def >> 24) != 2u || !rid || rid > kvp_slot::rid_mask) return 0;
                const auto it = module_.classes.find(def);
                if (it == module_.classes.end() || it->second.generic) return 0;
                if (elem == Element::Class && local_reference_vector(module_.classes, def) != Type{})
                    return static_cast<uint16_t>(kvp_slot::local_arr_tag | rid);
                if (elem == Element::ValueType && it->second.value_type &&
                    module_.type(def) == Type{Kind::Struct, def})
                    return static_cast<uint16_t>(kvp_slot::local_arr_tag | rid);
                return 0;
            }
            for (size_t i = 0; i < std::size(kvp_slot::builtin_arrays); ++i) {
                if (static_cast<uint8_t>(elem) == kvp_slot::builtin_arrays[i].element)
                    return static_cast<uint16_t>(kvp_slot::array_base + i);
            }
            return 0;
        }
        if (tag == Element::ValueType || tag == Element::Class) {
            const auto tok = named_token();
            if ((tok >> 24) == 1u && tag == Element::ValueType) {
                const uint32_t rid = tok & rid_mask;
                if (runtime_type(module_, rid, "Decimal")) return kvp_slot::decimal_code;
                if (runtime_type(module_, rid, "DateTime")) return kvp_slot::date_time_code;
                if (runtime_type(module_, rid, "TimeSpan")) return kvp_slot::time_span_code;
                if (runtime_type(module_, rid, "Guid")) return kvp_slot::guid_code;
                if (runtime_type(module_, rid, "DateOnly")) return kvp_slot::date_only_code;
                if (runtime_type(module_, rid, "TimeOnly")) return kvp_slot::time_only_code;
                if (runtime_type(module_, rid, "DateTimeOffset")) return kvp_slot::date_offset_code;
                return 0;
            }
            if ((tok >> 24) == 2u && kvp_slot::is_local_def_supported(module_, tok)) {
                const auto& cls = module_.classes.at(tok);
                const bool is_val = cls.value_type || enum_storage_tag(module_, tok) != 0;
                if ((tag == Element::ValueType) != is_val) return 0;
                return static_cast<uint16_t>(kvp_slot::local_def_tag | (tok & kvp_slot::rid_mask));
            }
            return 0;
        }
        if (tag == Element::GenericInst) {
            if (pos_ >= end_) return 0;
            const auto inner_tag = static_cast<Element>(read());
            const auto inner_tok = named_token();
            const auto inner_arity = compressed();
            if (inner_tag == Element::ValueType && inner_arity == 2u &&
                kvp_slot::is_closed_pair_ref(module_, inner_tok)) {
                const auto k = kvp_element(depth + 1);
                const uint16_t v = k ? kvp_element(depth + 1) : uint16_t{0};
                if (!k || !v) return 0;
                if (kvp_slot::is_int_pair_elements(k, v))
                    return kvp_slot::int_pair_to_code(kvp_slot::pair_type(k, v));
                if (k >= 2u && k < 64u && v >= 2u && v < 64u)
                    return static_cast<uint16_t>(kvp_slot::nested_pair_tag | (k << 6) | v);
            }
        }
        return 0;
    }

    uint32_t named_token() {
        const uint32_t coded = compressed();
        return ((coded & 3) == 0 ? 0x02000000u : 0x01000000u) | (coded >> 2);
    }

    Type argument(Element tag, bool value_slot = false) {
        const auto at = pos_;
        const uint32_t index = compressed();
        const auto* arguments = tag == Element::Var ? type_arguments : method_arguments;
        if (!arguments || index >= arguments->size()) {
            unsupported(at, "missing generic argument");
        }
        const auto result = (*arguments)[index];
        if (!value_slot && closed_static_receiver(result)) unsupported(at, "unsupported nested generic value slot");
        return result;
    }

    Type element_type(Element tag, bool byref = false) {
        if (tag == Element::I4) return {Kind::I32};
        if (tag == Element::Var || tag == Element::MethodVar) return argument(tag);
        if (tag == Element::ValueType || tag == Element::Class) {
            const auto target = named(tag, pos_ - 1);
            if (target.kind == Kind::Struct || target.kind == Kind::Rune ||
                target.kind == Kind::HashCode || (byref && target.kind == Kind::InlineBuffer) ||
                (target.kind == Kind::I32 && target.token >> 24 == 2)) return target;
        }
        unsupported(pos_ - 1, "unsupported element type");
    }

    const Module& module_;
    metadata::ByteReader bytes_;
    size_t pos_;
    size_t end_;
};

std::vector<Type> local_slots(const Module& module, const Method& method,
                              const std::vector<Type>* method_arguments,
                              const std::vector<Type>* type_arguments = nullptr) {
    if (!method.local_signature) return {};
    const auto range = module.tables.blob(module.tables.get(17, method.local_signature & rid_mask, 0));
    Slots slots(module, range);
    slots.local = true;
    slots.struct_arrays = true;
    slots.method_arguments = method_arguments;
    slots.type_arguments = type_arguments;
    if (slots.read() != 7 || slots.compressed() != method.local_count) {
        throw ParseError{3, range.offset, "local signature mismatch"};
    }
    return slots.list(method.local_count);
}

}  // namespace

bool closed_static_receiver(Type type) noexcept {
    return type.kind == Kind::Struct && closed_identity(type.token) && !closed_rank(type.token);
}

Type Shape::closed_local_reference() {
    auto start = *this;
    uint32_t owner;
    if (!start.take({0x15, 0x12}) || !start.type_def(owner) || !start.take({1})) return {};
    const auto found = module_.classes.find(owner);
    if (found == module_.classes.end()) return {};
    const auto& info = found->second;
    if (!info.generic || !info.extends_object || !info.sealed || info.is_interface || info.abstract ||
        (info.attributes & 0x1038u) || (info.attributes & 7u) > 1) return {};

    // Reuse the local signature reader for the argument, its constraints
    // and the exact heap identity, even inside a longer parameter list.
    const auto offset = static_cast<size_t>(bytes_ - module_.image.bytes.data());
    Slots slots(module_, {offset + 1, left_ - 1});
    auto next = *this;
    const auto item = slots.closed_reference_slot(next);
    if (item.kind != Kind::Object || !closed_identity(item.token) || closed_rank(item.token) ||
        closed_definition(item.token) != owner) return {};
    commit(next);
    return item;
}

Type named_numeric_argument(const Module& module, uint32_t token) {
    if (token >> 24 != 1) return {};
    if (runtime(module, token, "Half")) return {Kind::HalfBits, token};
    if (runtime(module, token, "Decimal")) return {Kind::Decimal, token};
    if (runtime(module, token, "Int128")) return {Kind::Int128Bits, token};
    if (runtime(module, token, "UInt128")) return {Kind::UInt128Bits, token};
    return {};
}

metadata::TypeNode generic_argument_node(const Module& module, Type argument) {
    metadata::TypeNode result{};
    if (local_enum_array(argument)) {
        const auto* storage = enum_array_storage(module, argument.token);
        if (!storage || storage->kind != argument.kind) unsupported(0, "invalid enum vector argument");
        result.kind = Element::SzArray;
        auto& item = result.children.emplace_back();
        item.kind = Element::ValueType;
        item.type_token = argument.token;
        return result;
    }
    if (enum_slot_storage(module, argument)) {
        result.kind = Element::ValueType;
        result.type_token = argument.token;
        return result;
    }
    if (kvp_slot::is_pair_type(argument)) {
        const auto ref = kvp_slot::find_runtime_ref(module, "KeyValuePair`2", map_namespace);
        if (!ref) unsupported(0, "missing KeyValuePair TypeRef");
        const auto [k, v] = kvp_slot::split_pair(argument);
        result.kind = Element::GenericInst;
        auto& head = result.children.emplace_back();
        head.kind = Element::ValueType;
        head.type_token = ref;
        result.children.push_back(kvp_slot::to_type_node(module, k));
        result.children.push_back(kvp_slot::to_type_node(module, v));
        if (result.children[1].kind == Element{} || result.children[2].kind == Element{})
            unsupported(0, "unsupported KeyValuePair generic argument");
        return result;
    }
    if (!argument.token && (argument.kind == Kind::Decimal || argument.kind == Kind::DateTime ||
                            argument.kind == Kind::TimeSpan || argument.kind == Kind::GuidValue ||
                            argument.kind == Kind::DateOnly || argument.kind == Kind::TimeOnly ||
                            argument.kind == Kind::DateTimeOffset)) {
        const auto code = kvp_slot::encode_type(module, argument);
        result = code ? kvp_slot::to_type_node(module, code) : metadata::TypeNode{};
        if (result.kind != Element{}) return result;
    }
    if (argument.kind == Kind::ObjectArray && (argument.token >> 24) == 2 &&
        local_reference_vector(module.classes, argument.token) == argument) {
        result.kind = Element::SzArray;
        auto& elem = result.children.emplace_back();
        elem.kind = Element::Class;
        elem.type_token = argument.token;
        return result;
    }
    if (argument.kind == Kind::ValueTuple) {
        namespace records = metadata::record_shape;
        tuple_argument_slot(module, argument);
        const auto owner = 0x01000000u | (argument.token & rid_mask);
        const auto pair = [owner](metadata::TypeNode& node) {
            node.kind = Element::GenericInst;
            node.children.resize(3);
            node.children[0].kind = Element::ValueType;
            node.children[0].type_token = owner;
        };
        pair(result);
        const auto tag = static_cast<uint8_t>(argument.token >> 24);
        for (size_t i = 0; i < 2; ++i) {
            const auto part = records::element(tag, i);
            auto& field = result.children[i + 1];
            if (records::is_tuple(part)) {
                pair(field);
                field.children[1].kind = static_cast<Element>(records::tuple_element(part, 0));
                field.children[2].kind = static_cast<Element>(records::tuple_element(part, 1));
            } else {
                field.kind = static_cast<Element>(part);
            }
        }
        if (tuple_argument(module, result) != argument) unsupported(0, "invalid tuple argument projection");
        return result;
    }
    for (const auto& shape : generic_vectors) {
        if (argument == Type{shape.kind}) {
            result.kind = Element::SzArray;
            result.children.emplace_back().kind = shape.element;
            return result;
        }
    }
    if (rectangular_type(argument) || struct_matrix_rank(argument)) {
        result.kind = Element::Array;
        const auto rank = struct_matrix_rank(argument);
        result.rank = rank ? rank : matrix_type_rank(argument);
        result.lower_bounds.resize(result.rank);
        auto& element = result.children.emplace_back();
        if (rank) {
            element = generic_argument_node(module, {Kind::Struct, struct_element_token(argument)});
        } else if (reference_matrix(argument)) {
            element.kind = Element::Class;
            element.type_token = reference_matrix_element(argument.token);
            if (local_reference_vector(module.classes, element.type_token) == Type{})
                unsupported(0, "invalid reference matrix argument");
        } else {
            const auto kind = matrix_element(argument);
            element.kind = kind == Kind::I64 ? Element::I8 : kind == Kind::U64 ? Element::U8 : Element::I4;
        }
        return result;
    }
    // A vector can itself be a declaring or method argument. Recover its
    // exact element before substituting it into another closed signature.
    if (closed_vector(argument)) {
        const auto element = closed_element(argument.token);
        if (closed_reference_vector(module, {Kind::TypeHandle, element}) != argument)
            unsupported(0, "invalid closed vector argument");
        result.kind = Element::SzArray;
        result.children.push_back(generic_argument_node(module, {Kind::Object, element}));
        return result;
    }
    if (argument == Type{Kind::I32}) result.kind = Element::I4;
    else if (argument == Type{Kind::I64}) result.kind = Element::I8;
    else if (argument == Type{Kind::F32}) result.kind = Element::R4;
    else if (argument == Type{Kind::F64}) result.kind = Element::R8;
    else if (tagged_scalar(argument)) result.kind = static_cast<Element>(argument.token);
    else if (argument == Type{Kind::String}) result.kind = Element::String;
    else if (argument == Type{Kind::Object}) result.kind = Element::Object;
    else if (argument.kind != Kind::Void && named_numeric_argument(module, argument.token) == argument) {
        result.kind = Element::ValueType;
        result.type_token = argument.token;
    } else if (argument.kind == Kind::StructArray && closed_static_receiver({Kind::Struct, argument.token})) {
        result.kind = Element::SzArray;
        result.children.push_back(generic_argument_node(module, {Kind::Struct, argument.token}));
    } else if (argument.kind == Kind::StructArray &&
             ((argument.token >> 24) == 2 || (argument.token >> 24) == 1) &&
             module.type(argument.token).kind == Kind::Struct) {
        result.kind = Element::SzArray;
        auto& element = result.children.emplace_back();
        element.kind = Element::ValueType;
        element.type_token = argument.token;
    } else if (closed_static_receiver(argument)) {
        result.kind = Element::GenericInst;
        auto& head = result.children.emplace_back();
        head.kind = Element::ValueType;
        head.type_token = closed_definition(argument.token);
        if (closed_pair_value(argument.token)) {
            result.children.push_back(closed_pair_arg_node(closed_pair_arg0(argument.token)));
            result.children.push_back(closed_pair_arg_node(closed_pair_arg1(argument.token)));
        } else {
            result.children.emplace_back().kind = static_cast<Element>((argument.token >> 19) & 31u);
        }
        if (generic_argument_type(module, result) != argument)
            unsupported(0, "invalid closed static receiver");
    } else if (argument.kind == Kind::Object && closed_identity(argument.token) && !closed_rank(argument.token)) {
        // Recover G<P> for a later MemberRef or MethodSpec. Preserve the
        // primitive tag, real vector element or named TypeDef in P.
        result.kind = Element::GenericInst;
        auto& head = result.children.emplace_back();
        head.kind = Element::Class;
        head.type_token = closed_definition(argument.token);
        auto& item = result.children.emplace_back();
        if (nested_projection(argument.token)) {
            // The inner projection always has a leaf, never another nested ID.
            item = generic_argument_node(module, {Kind::Object, nested_argument(argument.token)});
        } else if (imported_pair(argument.token)) {
            item.kind = Element::Class;
            item.type_token = imported_reference(argument.token);
        } else if (class_pair(argument.token)) {
            item.kind = Element::Class;
            item.type_token = 0x02000000u | ((argument.token >> 11) & class_pair_mask);
        } else {
            const auto tag = (argument.token >> 19) & 31u;
            if (closed_argument(tag)) item.kind = static_cast<Element>(tag);
            else {
                item.kind = Element::SzArray;
                item.children.emplace_back().kind = tag == 29 ? Element::I4 :
                                                    tag == 30 ? Element::String : Element::Object;
            }
        }
        if (generic_argument_type(module, result) != argument)
            unsupported(0, "invalid closed class argument");
    } else if (argument.kind == Kind::Object && (imported_reference_argument(module, argument.token) ||
                                                  ImportedClosure::array_element(module, argument.token))) {
        result.kind = Element::Class;
        result.type_token = argument.token;
    } else if (((argument.token >> 24) == 2 ||
               ((argument.token >> 24) == 1 && argument.kind == Kind::Struct)) &&
               module.type(argument.token) == argument) {
        result.kind = argument.kind == Kind::Struct ? Element::ValueType : Element::Class;
        result.type_token = argument.token;
    } else {
        unsupported(0, "unsupported generic caller argument");
    }
    return result;
}

Type generic_argument_type(const Module& module, const metadata::TypeNode& node) {
    const auto scalar = scalar_argument(node.kind);
    if (scalar.kind != Kind::Void) return scalar;
    switch (node.kind) {
    case Element::String: return {Kind::String};
    case Element::Object: return {Kind::Object};
    case Element::Array: {
        if (node.children.size() != 1 || !node.rank || node.sizes.size() > node.rank ||
            node.lower_bounds.size() > node.rank) throw ParseError{3, node.file_offset, "invalid matrix argument"};
        const auto type = matrix_projection(module, node.children.front(), node.rank);
        if (rectangular_type(type) || struct_matrix_rank(type)) return type;
        break;
    }
    case Element::SzArray:
        if (node.children.size() != 1) throw ParseError{3, node.file_offset, "invalid array argument"};
        for (const auto& shape : generic_vectors) {
            if (node.children.front().kind == shape.element) return {shape.kind};
        }
        if (node.children.front().kind == Element::GenericInst) {
            const auto element = generic_argument_type(module, node.children.front());
            if (closed_static_receiver(element)) return {Kind::StructArray, element.token};
            if (element.kind == Kind::Object) {
                const auto vector = closed_reference_vector(module, {Kind::TypeHandle, element.token});
                if (vector != Type{}) return vector;
            }
        }
        if (node.children.front().kind == Element::Class && (node.children.front().type_token >> 24) == 2) {
            const auto vector = local_reference_vector(module.classes, node.children.front().type_token);
            if (vector != Type{}) return vector;
        }
        if (node.children.front().kind == Element::ValueType) {
            const auto element = node.children.front().type_token;
            if (const auto* storage = enum_array_storage(module, element)) return {storage->kind, element};
            if (((element >> 24) == 2 || (element >> 24) == 1) && module.type(element).kind == Kind::Struct) {
                if ((element >> 24) == 2 && byref_like_attribute(module.image, module.tables, element, [](uint32_t) {})) {
                    throw ParseError{3, node.file_offset, "cannot form array of byref-like type"};
                }
                return {Kind::StructArray, element};
            }
        }
        break;
    case Element::GenericInst: {
        if (node.children.size() == 3 && node.children[0].kind == Element::ValueType &&
            kvp_slot::is_closed_pair_ref(module, node.children[0].type_token)) {
            const auto k = kvp_slot::encode_node(module, node.children[1]);
            const auto v = kvp_slot::encode_node(module, node.children[2]);
            const auto pair = kvp_slot::pair_type(k, v);
            if (kvp_slot::valid_pair(module, pair)) return pair;
            break;
        }
        if (node.children.size() == 3 && node.children[0].kind == Element::ValueType) {
            const auto owner = node.children[0].type_token;
            const auto payload = closed_pair_payload(module, owner, node.children[1], node.children[2]);
            if (!payload) break;
            if (metadata::MethodSignatureReader(module.pe, module.tables).type_arity(owner) != 2)
                throw ParseError{3, node.file_offset, "invalid closed pair receiver arity"};
            return {Kind::Struct, closed_tag | payload};
        }
        if (node.children.size() != 2) break;
        const auto& head = node.children.front();
        const auto& item = node.children.back();
        const auto owner = head.type_token;
        const auto payload = closed_payload(module, owner, item);
        const bool primitive = closed_argument(static_cast<uint32_t>(item.kind));
        if (head.kind == Element::ValueType && primitive && payload && item.children.empty()) {
            const auto found = module.classes.find(owner);
            // Class::value_type describes a materialized value layout, which
            // generic definitions deliberately lack. Validate the metadata base.
            if (found == module.classes.end()) break;
            const auto& info = found->second;
            if (!info.generic || !info.sealed || info.is_interface || info.abstract || info.enclosing ||
                (info.attributes & 0x1000u) || !runtime(module, info.base, "ValueType")) break;
            // The originating MethodSpec already validated constraints with
            // its registered images. Here reconstruct only its exact identity.
            if (metadata::MethodSignatureReader(module.pe, module.tables).type_arity(owner) != 1)
                throw ParseError{3, node.file_offset, "invalid closed static receiver arity"};
            return {Kind::Struct, closed_tag | payload};
        }
        if (head.kind != Element::Class || !payload || (primitive && !item.children.empty())) break;
        const auto found = module.classes.find(owner);
        if (found == module.classes.end()) throw ParseError{3, node.file_offset, "invalid closed class owner"};
        const auto& info = found->second;
        // An unsealed G<P> can still identify an initializer for primitive P.
        // A heap object or vector must pass the stricter constructor checks.
        if (!info.generic || !info.extends_object || info.is_interface || info.abstract ||
            (info.attributes & 7u) > 1 || (!info.sealed && !primitive)) break;
        const auto& leaf = item.kind == Element::GenericInst ? item.children.back() : item;
        if (leaf.kind == Element::Class && (module.classes.at(leaf.type_token).attributes & 7u) > 1) break;
        validate_local_type(module, owner, {item});
        return {Kind::Object, closed_tag | payload};
    }
    case Element::Class:
    case Element::ValueType:
        if (imported_argument(node) && (imported_reference_argument(module, node.type_token) ||
                                        ImportedClosure::array_element(module, node.type_token)))
            return {Kind::Object, node.type_token};
        // The constraint checker has already verified CLASS vs VALUETYPE.
        if (node.kind == Element::ValueType && node.children.empty()) {
            if (const auto tag = enum_storage_tag(module, node.type_token))
                return {tag >= 10 ? Kind::I64 : Kind::I32, node.type_token};
            const auto type = named_numeric_argument(module, node.type_token);
            if (type != Type{}) return type;
            if ((node.type_token >> 24) == 1) {
                const uint32_t rid = node.type_token & rid_mask;
                if (runtime_type(module, rid, "DateTime")) return {Kind::DateTime};
                if (runtime_type(module, rid, "TimeSpan")) return {Kind::TimeSpan};
                if (runtime_type(module, rid, "Guid")) return {Kind::GuidValue};
                if (runtime_type(module, rid, "DateOnly")) return {Kind::DateOnly};
                if (runtime_type(module, rid, "TimeOnly")) return {Kind::TimeOnly};
                if (runtime_type(module, rid, "DateTimeOffset")) return {Kind::DateTimeOffset};
            }
        }
        if ((node.type_token >> 24) == 2) return module.type(node.type_token);
        break;
    default: break;
    }
    unsupported(node.file_offset, "unsupported generic method argument");
}

namespace {

// The declaration has only fixed parameters. A local vararg MemberRef
// repeats that prefix and inserts a sentinel before its optional tail.
// Never infer a vararg shape from a normalized I32 (e.g. Boolean).
Signature vararg_signature(const Module& module, uint32_t token, Slots& slots, size_t start) {
    const auto count = slots.compressed();
    if (count > slot_limit) throw ParseError{7, start, "typed vararg slot limit"};
    uint32_t fixed = count;
    if (token >> 24 == 10) {
        const auto row = token & rid_mask;
        const auto parent = module.tables.get(10, row, 0);
        if ((parent & 7) != 3) unsupported(start, "requires a local vararg declaration");
        const auto rid = parent >> 3;
        if (!rid || rid > module.image.methods.size()) throw ParseError{3, start, "invalid vararg target"};
        const auto& method = module.image.methods[rid - 1];
        if (method.calling_convention != 5 || !(method.flags & 0x10) ||
            method.name != module.tables.string(module.tables.get(10, row, 1))) {
            throw ParseError{3, start, "vararg declaration mismatch"};
        }
        // This is a MethodDef, so the check cannot follow a second MemberRef.
        const auto declaration = module.signature(0x06000000u | rid);
        fixed = static_cast<uint32_t>(declaration.parameters.size());
        if (fixed > count) throw ParseError{3, start, "missing fixed vararg parameter"};
    }
    if (static_cast<Element>(slots.read()) != Element::I4) unsupported(start, "requires Int32 vararg result");
    for (uint32_t i = 0; i < count; ++i) {
        if (i == fixed && slots.read() != 0x41) throw ParseError{3, start, "missing vararg sentinel"};
        const auto element = slots.read();
        if (element == 0x41) throw ParseError{3, start, "misplaced vararg sentinel"};
        if (static_cast<Element>(element) != Element::I4) unsupported(start, "requires Int32 vararg inputs");
    }
    slots.finish();
    return {{Kind::I32}, std::vector<Type>(count, Type{Kind::I32}), false};
}

bool local_generic_parent(const Module& module, uint32_t row) {
    const auto parent = module.tables.get(10, row, 0);
    if ((parent & 7) != 4) return false;
    const auto spec = metadata::read_type_spec(module.pe, module.tables, 0x1b000000u | (parent >> 3), {0, 1});
    return spec.type.kind == Element::GenericInst && (spec.type.children.front().type_token >> 24) == 2;
}

}  // namespace

static ClosedMethod complete_closed_method(const Module& module, const Method& method, uint8_t convention,
                                           ClosedMethod closed, bool interface_slot = false) {
    Slots slots(module, {method.signature_offset, method.signature_size});
    slots.closing = true;
    // Local static MethodSpecs have an exact tuple closure and a validated
    // Param direction contract for tagged managed references.
    slots.local_static_spec = convention == 0x10 && (method.flags & 0x10u) &&
                              closed.declaring_arguments.empty() && !interface_slot;
    if (!slots.local_static_spec) {
        for (const auto type : closed.arguments) {
            if (local_enum_array(type) || enum_slot_storage(module, type))
                unsupported(method.signature_offset, "unsupported enum method owner");
        }
    }
    slots.struct_arrays = true;
    slots.type_arguments = &closed.declaring_arguments;
    slots.method_arguments = &closed.arguments;
    if (slots.read() != convention || ((convention & 0x10u) && slots.compressed() != closed.arguments.size())) {
        throw ParseError{3, method.signature_offset, "invalid generic method signature"};
    }
    const auto count = slots.compressed();
    // Only the matching generic task return opens the async input shapes.
    // Verification also checks the actual kickoff and its captured fields.
    if (convention == 0x10 && (method.flags & 0x10u) && !interface_slot &&
        closed.declaring_arguments.empty() && closed.arguments.size() == 1)
        slots.async_signature = closed_async::scalar(closed.arguments.front());
    closed.signature.result = slots.slot(true);
    if (slots.async_signature && closed.signature.result != slots.async_signature->task &&
        closed.signature.result != slots.async_signature->value) slots.async_signature = nullptr;
    // A resolved static MethodDef can take ref S<!!0> or ref S<!0>.
    // Resolve the actual argument in this body's scope before exposing
    // the exact closed StructAddress. Never export a byref result here.
    slots.closed_static = !interface_slot && !(convention & 0x20u) && (method.flags & 0x10u);
    closed.signature.parameters = slots.list(count);
    // Keep precise identities on both argument lists. The verifier consumes
    // stack types, while frame stores and returns need the narrow storage tag.
    const auto project = [&](Type& type, size_t index) {
        if (const auto tag = enum_slot_storage(module, type)) type = enum_scalar_storage(tag);
        if (!tagged_scalar(type)) return;
        if (type.token <= static_cast<uint32_t>(Element::U2)) {
            if (closed.storage.empty()) closed.storage.resize(count + 1);
            closed.storage[index] = static_cast<uint8_t>(type.token);
        }
        if (index && interface_slot && type.token == static_cast<uint32_t>(Element::U4)) return;
        if (!index || type.token != static_cast<uint32_t>(Element::Boolean)) type.token = 0;
    };
    project(closed.signature.result, 0);
    for (size_t i = 0; i < count; ++i) project(closed.signature.parameters[i], i + 1);
    closed.locals = local_slots(module, method, &closed.arguments, &closed.declaring_arguments);
    return closed;
}

bool valid_closed_integer_signature(const Module& module, const Function& body) {
    if (!body.method || body.origin || body.method_arguments.empty() || !body.declaring_arguments.empty() ||
        body.owner_instance || body.signature.instance || body.method->calling_convention != 0x10 ||
        !(body.method->flags & 0x10u) || declaring_type(module, body.method->token) != body.owner ||
        module.classes.at(body.owner).generic) return false;
    ClosedMethod instance{};
    instance.method = body.method->token;
    instance.arguments = body.method_arguments;
    const auto expected = complete_closed_method(module, *body.method, 0x10, std::move(instance));
    return indirect::equal(expected.signature, body.signature) && expected.storage == body.storage &&
           expected.locals == body.locals;
}

ClosedMethod close_static_body(const Module& module, Type receiver, uint32_t token) {
    const auto type = generic_argument_node(module, receiver);
    const auto& method = module.image.methods.at((token & rid_mask) - 1);
    if (!closed_static_receiver(receiver) || (type.children.size() != 2 && type.children.size() != 3) ||
        type.children.front().type_token != declaring_type(module, token) ||
        !(method.flags & 0x10u) || method.calling_convention)
        throw ParseError{3, method.signature_offset, "invalid closed static implementation"};
    ClosedMethod closed{};
    closed.method = token;
    for (size_t i = 1; i < type.children.size(); ++i)
        closed.declaring_arguments.push_back(generic_argument_type(module, type.children[i]));
    return complete_closed_method(module, method, 0, std::move(closed));
}

static ClosedMethod close_local_method(const Module& module, uint32_t token,
                                        const std::vector<Type>& caller_method_arguments,
                                        const std::vector<Type>& caller_type_arguments, bool instance,
                                        bool constructor = false, ManagedCalls* images = nullptr,
                                        bool interface_slot = false, metadata::ClosedMethodSpec* binding = nullptr,
                                        uint32_t direct_base = 0, bool closed_instance = false,
                                        uint32_t caller_owner = 0) {
    const auto nodes = [&](const std::vector<Type>& arguments) {
        if (arguments.size() > 64) throw ParseError{7, 0, "generic caller arity limit"};
        std::vector<metadata::TypeNode> result;
        result.reserve(arguments.size());
        for (const auto argument : arguments) result.push_back(generic_argument_node(module, argument));
        return result;
    };
    const auto types = nodes(caller_type_arguments);
    const auto methods = nodes(caller_method_arguments);
    const auto close = [&] {
        const auto* imports = ImportedClosure::lookup(module);
        if (images && !imports) return scoped_method_spec(module, token, types, methods, *images);
        auto pending = metadata::generic_detail::prepare(module.pe, module.tables, token, types, methods);
        const auto& arguments = pending.call.declaring_arguments;
        // During an instance import retry, only route method arguments that
        // actually resolve through this overlay. Keep static interface
        // constraints and all other signatures on the scoped method path.
        const auto from_library = [&](const metadata::TypeNode& arg) {
            const auto& type = arg.kind == Element::SzArray && arg.children.size() == 1
                ? arg.children.front() : arg;
            const auto& leaf = type.kind == Element::GenericInst && type.children.size() == 2 &&
                type.children.front().kind == Element::Class && (type.children.front().type_token >> 24) == 2
                ? type.children.back() : type;
            return imported_argument(leaf) && (imported_reference_argument(module, leaf.type_token) ||
                                               ImportedClosure::array_element(module, leaf.type_token));
        };
        const auto has_imported_base = [&](uint32_t owner_token) {
            for (size_t depth = 0; depth < 64 && (owner_token >> 24) == 2 && module.classes.count(owner_token); ++depth) {
                const auto& current = module.classes.at(owner_token);
                for (const auto iface : current.interfaces) {
                    if ((iface >> 24) != 27) continue;
                    const auto blob = module.tables.blob(module.tables.get(27, iface & rid_mask, 0));
                    if (blob.size >= 4 && module.image.bytes[blob.offset] == 0x15 &&
                        module.image.bytes[blob.offset + 1] == 0x12 &&
                        (module.image.bytes[blob.offset + 2] & 3u) == 1u)
                        return true;
                }
                if (current.extends_object || !current.base) return false;
                const auto base = current.base;
                if (((base >> 24) == 1 && module.classes.count(base) && module.classes.at(base).instance_supported) ||
                    (base >> 24) == 0xe1 || (base & 0xff000000u) == imported_instance_tag)
                    return true;
                owner_token = base;
            }
            return false;
        };
        const auto& args = pending.call.arguments;
        const bool derived = constructor &&
            derived_projection(module, pending.call.declaring_type, arguments) != Type{};
        if (imports && (derived || (instance && has_imported_base(pending.call.declaring_type)) ||
                        (arguments.size() == 1 && imported_argument(arguments.front())) ||
                        std::any_of(args.begin(), args.end(), from_library)))
            return metadata::generic_detail::close_local_with_imports(module.pe, module.tables,
                                                                    std::move(pending), *imports);
        if (images) return scoped_method_spec(module, token, types, methods, *images);
        return metadata::generic_detail::close_local(module.pe, module.tables, std::move(pending), nullptr);
    };
    auto spec = close();
    const auto& method = module.image.methods.at((spec.method_token & rid_mask) - 1);
    if (declaring_type(module, spec.method_token) != spec.declaring_type) {
        throw ParseError{3, method.signature_offset, "inconsistent generic method owner"};
    }
    const auto& owner = module.classes.at(spec.declaring_type);
    if (owner.generic != !spec.declaring_arguments.empty()) {
        throw ParseError{3, method.signature_offset, "unbound generic declaring type"};
    }
    const uint8_t convention = (constructor || interface_slot || closed_instance) ? 0x20 : instance ? 0x30 :
                               spec.arguments.empty() ? 0 : 0x10;
    if (interface_slot) {
        if ((token >> 24) != 10 || !owner.generic || !owner.is_interface || !spec.arguments.empty() ||
            (method.flags & 0x177u) != 0x146u || method.calling_convention != convention)
            unsupported(method.signature_offset, "requires a closed virtual interface slot");
    } else if (closed_instance) {
        const bool value = runtime(module, owner.base, "ValueType") && !owner.enclosing;
        const auto& args = spec.declaring_arguments;
        const auto access = method.flags & 7u;
        const bool same_owner = caller_owner && caller_owner == spec.declaring_type;
        const bool accessible = access == 6u || access == 3u || access == 5u ||
                                (same_owner && (access == 1u || access == 2u || access == 4u));
        if ((token >> 24) != 10 || !owner.generic ||
            (!owner.extends_object && !value) || !owner.sealed ||
            owner.abstract || owner.is_interface || (owner.attributes & 0x1038u) != (value ? 8u : 0u) ||
            (owner.attributes & 7u) > 2 ||
            !spec.arguments.empty() || args.size() != 1 ||
            !closed_payload(module, spec.declaring_type, args.front()) ||
            (spec.declaring_type & rid_mask) > closed_rid_mask ||
            method.name == ".ctor" || method.name == ".cctor" ||
            (method.flags & 0x410u) != 0 || method.calling_convention != convention ||
            !accessible || (method.impl_flags & 0x27u))
            unsupported(method.signature_offset, "requires an accessible closed instance method");
    } else if (constructor) {
        const bool value = runtime(module, owner.base, "ValueType") && !owner.enclosing;
        const auto& args = spec.declaring_arguments;
        const auto projected = derived_projection(module, spec.declaring_type, args).token;
        const auto flags = method.flags & ~0x80u;
        const bool assembly = projected && (flags == 0x1803u || flags == 0x1805u);
        const bool family = projected && projected == direct_base && (flags == 0x1802u || flags == 0x1804u);
        const bool valid_closed_args = args.size() == 1
            ? closed_payload(module, spec.declaring_type, args.front()) != 0
            : (value && args.size() == 2 &&
               closed_pair_payload(module, spec.declaring_type, args[0], args[1]) != 0);
        if ((token >> 24) != 10 || !owner.generic ||
            (!projected && ((!owner.extends_object && !value) || !owner.sealed)) ||
            owner.abstract || owner.is_interface || (owner.attributes & 0x1038u) != (value ? 8u : 0u) ||
            (owner.attributes & 7u) > 2 ||
            !spec.arguments.empty() ||
            (!projected && !valid_closed_args) ||
            (spec.declaring_type & rid_mask) > closed_rid_mask ||
            method.name != ".ctor" || method.calling_convention != convention ||
            (!assembly && !family && flags != 0x1806u) || (method.impl_flags & 0x27u))
            unsupported(method.signature_offset, "requires an accessible closed constructor");
    } else if (instance) {
        if ((token >> 24) != 43 || spec.arguments.empty() || owner.value_type ||
            (owner.generic && (!owner.is_interface || spec.referenced_type != spec.declaring_type ||
                               !(module.tables.get(43, token & rid_mask, 0) & 1u))) ||
            (!owner.is_interface && !owner.instance_supported) || (method.impl_flags & 0x27u) ||
            (method.flags & 0x57u) != 0x46u || method.calling_convention != convention)
            unsupported(method.signature_offset, "requires a public generic virtual method");
    } else if (!(method.flags & 0x10) || method.calling_convention != convention) {
        unsupported(method.signature_offset, "requires a static managed method");
    }

    ClosedMethod closed{};
    closed.method = spec.method_token;
    closed.signature.instance = instance;
    for (const auto& node : spec.arguments) {
        const auto tuple = convention == 0x10 && !owner.generic && !owner.is_interface && !owner.delegate
            ? tuple_argument(module, node) : Type{};
        closed.arguments.push_back(tuple != Type{} ? tuple : generic_argument_type(module, node));
    }
    for (const auto& node : spec.declaring_arguments) {
        closed.declaring_arguments.push_back(generic_argument_type(module, node));
    }
    if (binding) *binding = std::move(spec);
    return complete_closed_method(module, method, convention, std::move(closed), interface_slot);
}

ClosedMethod scoped_method(const Module& module, uint32_t token, const Function& caller, ManagedCalls& images) {
    return close_local_method(module, token, caller.method_arguments, caller.declaring_arguments,
                              false, false, &images);
}

ClosedMethod close_method(const Module& module, uint32_t token,
                          const std::vector<Type>& caller_method_arguments,
                          const std::vector<Type>& caller_type_arguments) {
    return close_local_method(module, token, caller_method_arguments, caller_type_arguments, false);
}

ClosedMethod close_interface_slot(const Module& module, uint32_t member) {
    return close_local_method(module, member, {}, {}, true, false, nullptr, true);
}

ClosedMethod close_interface_slot(const Module& module, uint32_t member,
                                  const std::vector<Type>& caller_method_arguments,
                                  const std::vector<Type>& caller_type_arguments,
                                  metadata::ClosedMethodSpec* binding) {
    return close_local_method(module, member, caller_method_arguments, caller_type_arguments,
                              true, false, nullptr, true, binding);
}

ClosedMethod close_local_constructor(const Module& module, uint32_t token,
                                     const std::vector<Type>& method_arguments,
                                     const std::vector<Type>& declaring_arguments, ManagedCalls* images,
                                     uint32_t direct_base) {
    return close_local_method(module, token, method_arguments, declaring_arguments,
                              true, true, images, false, nullptr, direct_base);
}

ClosedMethod close_local_instance_method(const Module& module, uint32_t token,
                                         const std::vector<Type>& method_arguments,
                                         const std::vector<Type>& declaring_arguments, ManagedCalls* images,
                                         uint32_t caller_owner) {
    return close_local_method(module, token, method_arguments, declaring_arguments,
                              true, false, images, false, nullptr, 0, true, caller_owner);
}

bool valid_local_instance_body(const Module& module, const Method& method,
                               const std::vector<Type>& declaring_arguments,
                               const std::vector<Type>& method_arguments,
                               const Signature& signature, const std::vector<Type>& locals,
                               const std::vector<uint8_t>& storage) {
    if (!method_arguments.empty() || declaring_arguments.size() != 1) return false;
    const auto owner_token = declaring_type(module, method.token);
    const auto found = module.classes.find(owner_token);
    if (found == module.classes.end()) return false;
    const auto& owner = found->second;
    const bool value = runtime(module, owner.base, "ValueType") && !owner.enclosing;
    if (!owner.generic || (!owner.extends_object && !value) || !owner.sealed ||
        owner.abstract || owner.is_interface || (owner.attributes & 0x1038u) != (value ? 8u : 0u) ||
        (owner.attributes & 7u) > 2 || (owner_token & rid_mask) > closed_rid_mask ||
        method.name == ".ctor" || method.name == ".cctor" ||
        (method.flags & 0x410u) != 0 || method.calling_convention != 0x20 ||
        (method.impl_flags & 0x27u))
        return false;
    const auto arg_node = generic_argument_node(module, declaring_arguments.front());
    if (!closed_payload(module, owner_token, arg_node)) return false;
    ClosedMethod expected{};
    expected.method = method.token;
    expected.signature.instance = true;
    expected.declaring_arguments = declaring_arguments;
    expected = complete_closed_method(module, method, 0x20, std::move(expected), false);
    return indirect::equal(expected.signature, signature) &&
           expected.locals == locals && expected.storage == storage;
}

Type closed_constructor_type(const Module& module, uint32_t owner, const std::vector<Type>& types) {
    if (const auto type = derived_type(module, owner, types); type != Type{}) return type;
    if (types.size() == 2 && runtime(module, module.classes.at(owner).base, "ValueType")) {
        const auto a0 = generic_argument_node(module, types[0]);
        const auto a1 = generic_argument_node(module, types[1]);
        const auto payload = closed_pair_payload(module, owner, a0, a1);
        if (!payload) return {};
        const Type value{Kind::Struct, closed_tag | payload};
        generic_argument_node(module, value);
        return value;
    }
    if (types.size() != 1) return {};
    const auto argument = types.front();
    if (!runtime(module, module.classes.at(owner).base, "ValueType"))
        return closed_instance_type(module, owner, argument);
    const auto item = generic_argument_node(module, argument);
    const auto payload = closed_payload(module, owner, item);
    if (!payload || !closed_argument(static_cast<uint32_t>(item.kind))) return {};
    const Type value{Kind::Struct, closed_tag | payload};
    generic_argument_node(module, value);
    return value;
}

ClosedMethod close_virtual_method(const Module& module, uint32_t token,
                                  const std::vector<Type>& caller_method_arguments,
                                  const std::vector<Type>& caller_type_arguments,
                                  metadata::ClosedMethodSpec* binding) {
    auto closed = close_local_method(module, token, caller_method_arguments, caller_type_arguments,
                                     true, false, nullptr, false, binding);
    const auto supported = [](Type value) {
        return value.kind == Kind::I32 || value.kind == Kind::String || value == Type{Kind::Object};
    };
    if ((closed.signature.result.kind != Kind::Void && !supported(closed.signature.result)) ||
        !std::all_of(closed.signature.parameters.begin(), closed.signature.parameters.end(), supported) ||
        !std::all_of(closed.arguments.begin(), closed.arguments.end(), supported) ||
        !std::all_of(closed.declaring_arguments.begin(), closed.declaring_arguments.end(), supported))
        unsupported(module.tables.offset(43, token & rid_mask, 1), "unsupported generic virtual signature");
    return closed;
}

ClosedMethod constrained_declaration(const Module& module, uint32_t token, const Function& caller,
                                     metadata::ClosedMethodSpec& binding) {
    // Preserve the declaring and method scopes until after MemberRef lookup.
    auto slot = close_local_method(module, token, caller.method_arguments, caller.declaring_arguments,
                                   true, false, nullptr, (token >> 24) == 10, &binding);
    const auto scalar = [](Type t) {
        return t.kind == Kind::I32 || t.kind == Kind::I64 || t.kind == Kind::F32 ||
               t.kind == Kind::F64 || t.kind == Kind::String;
    };
    if (slot.declaring_arguments.empty() ||
        !std::all_of(slot.declaring_arguments.begin(), slot.declaring_arguments.end(), scalar) ||
        !std::all_of(slot.arguments.begin(), slot.arguments.end(), scalar) ||
        !std::all_of(slot.signature.parameters.begin(), slot.signature.parameters.end(), scalar) ||
        (slot.signature.result != Type{} && !scalar(slot.signature.result))) {
        unsupported(binding.origin.signature.offset, "unsupported constrained interface signature");
    }
    return slot;
}

ClosedMethod constrained_body(const Module& module, const Method& method,
                             const std::vector<Type>& types, const std::vector<Type>& arguments) {
    ClosedMethod body{};
    body.method = method.token;
    body.signature.instance = true;
    body.declaring_arguments = types;
    body.arguments = arguments;
    return complete_closed_method(module, method, arguments.empty() ? 0x20 : 0x30, std::move(body), arguments.empty());
}

Type constrained_value_type(const Module& module, uint32_t owner, const std::vector<Type>& types) {
    if (types.size() != 1) return {};
    metadata::TypeNode value{};
    value.kind = Element::GenericInst;
    auto& head = value.children.emplace_back();
    head.kind = Element::ValueType;
    head.type_token = owner;
    value.children.push_back(generic_argument_node(module, types.front()));
    return generic_argument_type(module, value);
}

ClosedMethod close_initializer(const Module& module, uint32_t method,
                               const std::vector<Type>& declaring_arguments) {
    if (method >> 24 != 6) throw ParseError{3, 0, "expected initializer MethodDef"};
    const auto owner = declaring_type(module, method);
    const auto& info = module.classes.at(owner);
    if (!info.generic || info.initializer != method) {
        throw ParseError{3, 0, "expected generic type initializer"};
    }
    const auto& tables = module.tables;
    if (declaring_arguments.size() > 64 || tables.count(42) > 65536) {
        throw ParseError{7, tables.count_offset(42), "initializer generic argument limit"};
    }
    const uint32_t key = (owner & rid_mask) << 1;
    size_t arity = 0;
    for (uint32_t row = 1; row <= tables.count(42); ++row) {
        if (tables.get(42, row, 2) == key) ++arity;
    }
    if (arity != declaring_arguments.size()) {
        throw ParseError{3, tables.offset(2, owner & rid_mask, 0), "initializer type arity mismatch"};
    }
    for (const auto type : declaring_arguments) generic_argument_node(module, type);
    // Module construction checked that this is the unique static void .cctor().
    // Its body can use !n, but there is no caller method argument scope.
    ClosedMethod closed{};
    closed.method = method;
    closed.declaring_arguments = declaring_arguments;
    closed.signature = module.signature(method);
    closed.locals = local_slots(module, module.image.methods.at((method & rid_mask) - 1),
                                nullptr, &closed.declaring_arguments);
    return closed;
}

Type closed_type(const Module& module, uint32_t type_token, const std::vector<Type>& method_arguments,
                 const std::vector<Type>& type_arguments) {
    if ((type_token >> 24) != 27) return module.type(type_token);
    if (method_arguments.size() > 64 || type_arguments.size() > 64) {
        throw ParseError{7, 0, "generic caller arity limit"};
    }
    for (const auto argument : method_arguments) generic_argument_node(module, argument);
    for (const auto argument : type_arguments) generic_argument_node(module, argument);
    const metadata::GenericScope scope{static_cast<uint32_t>(type_arguments.size()),
                                       static_cast<uint32_t>(method_arguments.size())};
    const auto spec = metadata::read_type_spec(module.pe, module.tables, type_token, scope);
    Slots slots(module, spec.origin.signature);
    slots.type_operand = true;
    slots.method_arguments = &method_arguments;
    slots.type_arguments = &type_arguments;
    const auto result = slots.slot(false, false, &spec.type);
    slots.finish();
    return result;
}

Type Module::type(uint32_t token) const {
    const uint32_t row = token & rid_mask;
    switch (token >> 24) {
    case 1: {
        // A resolved application interface is a reference slot, never a
        // constructible class. Only the plan-local overlay can publish it,
        // along with admitted cross-assembly value types.
        const auto imported = classes.find(token);
        if (imported != classes.end()) {
            if (imported->second.instance_supported || imported->second.is_interface) return {Kind::Object, token};
            if (imported->second.value_type) return {Kind::Struct, token};
        }
        return framework(*this, token);
    }
    case 2: {
        const auto found = classes.find(token);
        if (found == classes.end()) throw ParseError{3, 0, "unknown TypeDef"};
        if (found->second.generic) {
            unsupported(tables.offset(2, row, 0), "open generic TypeDef");
        }
        if (found->second.delegate) return {Kind::Delegate, token};
        // Release state machines may use automatic layout. They have a
        // dedicated checked representation, separate from ordinary structs.
        if (found->second.sealed && async_machine_type(*this, token)) return {Kind::AsyncMachine, token};
        if (found->second.value_type) {
            user_inline_array::Info inline_info{};
            if (user_inline_array::inspect(*this, token, inline_info)) {
                return {Kind::InlineBuffer, user_inline_array::encode_token(token, inline_info.element_tag)};
            }
            return {Kind::Struct, token};
        }
        if (exception_base(*this, token)) return {Kind::Exception, token};
        // Local interfaces and abstract classes are valid reference types.
        // Only newobj requires a concrete receiver with a supported layout.
        if (!found->second.is_interface && !found->second.instance_supported) {
            unsupported(tables.offset(2, row, 3), "unsupported TypeDef layout or hierarchy");
        }
        return {Kind::Object, token};
    }
    case 27: return closed_type(*this, token, single_i32());
    default: throw ParseError{3, 0, "expected a type token"};
    }
}

Signature Module::signature(uint32_t token) const {
    const bool instantiated = token >> 24 == 43;
    if (token >> 24 == 10 && local_generic_parent(*this, token & rid_mask)) {
        return close_method(*this, token).signature;
    }
    if (token >> 24 == 43) {
        const auto target = tables.get(43, token & rid_mask, 0);
        if ((target & 1u) == 0 || local_generic_parent(*this, target >> 1)) {
            return close_method(*this, token).signature;
        }
        const auto spec = metadata::read_method_spec(pe, tables, token);
        if (spec.arguments.size() != 1 || spec.arguments[0].kind != Element::I4) {
            unsupported(spec.origin.signature.offset, "requires one I4 method argument");
        }
        token = spec.method_token;
    }
    const uint32_t table = token >> 24;
    const uint32_t row = token & rid_mask;
    const bool ref = table == 10;
    if (!ref && table != 6) throw ParseError{3, 0, "expected a method token"};
    const auto range = tables.blob(tables.get(table, row, ref ? 2 : 4));
    Slots slots(*this, range);
    slots.struct_arrays = !ref;
    slots.definition = !ref;
    if (!ref) slots.method_token = token;
    const uint8_t flags = slots.read();
    if (flags == 5 && !instantiated) return vararg_signature(*this, token, slots, range.offset);
    if ((flags & ~0x30) == 5) unsupported(range.offset, "unsupported vararg calling convention");
    if ((flags & ~0x30) != 0) throw ParseError{3, range.offset, "invalid method convention"};
    const uint32_t arity = (flags & 0x10) ? slots.compressed() : 0;
    if (arity > 1) unsupported(range.offset, "unsupported method arity");
    if (arity == 1) slots.method_arguments = &single_i32();
    const bool instance = (flags & 0x20) != 0;
    uint32_t owner = 0;
    if (ref) {
        const uint32_t parent = tables.get(10, row, 0);
        if ((parent & 7) == 4) {
            const auto kind = type(0x1b000000u | (parent >> 3)).kind;
            if (kind == Kind::Span || kind == Kind::ReadOnlySpan || kind == Kind::Segment ||
                kind == Kind::Memory || kind == Kind::ReadOnlyMemory || kind == Kind::NullableInt) {
                slots.type_arguments = &single_i32();
            }
        } else if ((parent & 7) <= 1) {
            owner = ((parent & 7) ? 0x01000000u : 0x02000000u) | (parent >> 3);
        } else {
            unsupported(tables.offset(10, row, 0), "unsupported member parent");
        }
        metadata::decode_method_signature(image.bytes.data() + range.offset, range.size, range.offset,
            {tables.count(2), tables.count(1), slots.type_arguments ? 1u : 0u, arity}, !instance);
    } else {
        owner = declaring_type(*this, token);
        // CallSiteBinder.Bind is the only supported override exposing these
        // expression tree handles. Validate its raw shape before projection.
        const auto& body = image.methods.at(row - 1);
        if (flags == 0x20 && body.name == "Bind" && (body.flags & 0x557u) == 0x46u &&
            dynamic_type(*this, classes.at(owner).base) == dynamic_detail::site_binder) {
            Shape shape(*this, range);
            uint32_t expression = 0, label = 0;
            if (shape.take({0x20, 3, 0x12}) && shape.type_ref(expression) &&
                dynamic_type(*this, expression) == dynamic_detail::expression &&
                shape.take({0x1d, 0x1c}) && dynamic_parameter_view(*this, shape) &&
                shape.take({0x12}) && shape.type_ref(label) && shape.end() &&
                dynamic_type(*this, label) == dynamic_detail::label_target) {
                return {dynamic_detail::expression, {{Kind::ObjectArray}, dynamic_detail::parameter_view,
                                                    dynamic_detail::label_target}, true};
            }
        }
        // Only the verified Pin virtual slot may return a MemoryHandle.
        if (instance && !arity && body.name == "Pin" && memory_manager_base(*this, classes.at(owner).base)) {
            Signature special{{Kind::MemoryHandle}, {{Kind::I32}}, true};
            if (memory_manager_override(*this, token, special)) return special;
        }
        // Verified Stream.Seek override receives SeekOrigin as an Int32 enum.
        if (instance && !arity && body.name == "Seek" && io_record::stream_base(*this, classes.at(owner).base)) {
            uint32_t slot = 0;
            if (io_record::stream_override_slot(*this, token, slot) && slot == 13u)
                return Signature{{Kind::I64}, {{Kind::I64}, {Kind::I32}}, true};
        }
    }
    const uint32_t count = slots.compressed();
    const Type result = slots.slot(true);
    const bool delegate_ctor = instance && !arity && count == 2 && result.kind == Kind::Void &&
        owner && tables.string(tables.get(table, row, ref ? 1 : 3)) == ".ctor" &&
        type(owner).kind == Kind::Delegate;
    return {result, slots.list(count, delegate_ctor), instance};
}

size_t indirect::project(const Module& module, size_t offset, size_t available, Projection& output) {
    return Slots(module, {offset, available}).inline_signature(output);
}

Signature Module::standalone(uint32_t token) const {
    if (token >> 24 != 17) throw ParseError{3, 0, "expected StandAloneSig"};
    const auto range = tables.blob(tables.get(17, token & rid_mask, 0));
    indirect::Projection signature;
    const auto length = indirect::project(*this, range.offset, range.size, signature);
    if (length) {
        if (length != range.size) throw ParseError{3, range.offset + length, "trailing calli signature"};
        return std::move(signature.signature);
    }

    // StandAloneMethodSig shares the payload grammar of FNPTR. Validate
    // the entire rejected shape, including vararg sentinel placement, while
    // preserving the original file offsets and bounding the temporary copy.
    if (range.size > 256u * 1024u) throw ParseError{7, range.offset, "calli signature budget"};
    std::vector<uint8_t> spec;
    spec.reserve(range.size + 1);
    spec.push_back(static_cast<uint8_t>(Element::FunctionPointer));
    const auto* begin = image.bytes.data() + range.offset;
    spec.insert(spec.end(), begin, begin + range.size);
    metadata::decode_type_spec(spec.data(), spec.size(), range.offset - 1,
                               {tables.count(2), tables.count(1), 0x10000u, 0x10000u});
    unsupported(range.offset, "unsupported static managed calli signature");
}

std::vector<Type> Module::locals(const Method& method) const {
    return local_slots(*this, method, (method.calling_convention & 0x10) ? &single_i32() : nullptr);
}

std::vector<Type> closed_locals(const Module& module, const Method& method,
                                const std::vector<Type>& method_arguments,
                                const std::vector<Type>& type_arguments) {
    if (method_arguments.size() > 64 || type_arguments.size() > 64) {
        throw ParseError{7, method.signature_offset, "generic caller arity limit"};
    }
    // Match closed_type: invalid arguments must not manufacture local handles
    // or addresses, including when the method never refers to that argument.
    for (const auto argument : method_arguments) generic_argument_node(module, argument);
    if (const auto* nested = ImportedNested::method(module, method.token, type_arguments)) {
        nested->validate();
    } else {
        for (const auto argument : type_arguments) generic_argument_node(module, argument);
    }
    return local_slots(module, method, &method_arguments, &type_arguments);
}

Field Module::field(uint32_t token) const {
    if (token >> 24 == 10) unsupported(0, "external field reference");
    if (token >> 24 != 4) throw ParseError{3, 0, "expected FieldDef"};
    const uint32_t row = token & rid_mask;
    const uint32_t flags = tables.get(4, row, 0);
    const auto range = tables.blob(tables.get(4, row, 2));
    Slots slots(*this, range);
    if (slots.read() != 6) throw ParseError{3, range.offset, "invalid field signature"};
    const auto shape = metadata::decode_type_spec(
        image.bytes.data() + range.offset + 1, range.size - 1, range.offset + 1,
        {tables.count(2), tables.count(1), 0x10000u, 0});
    const bool is_static = (flags & 0x10) != 0;
    slots.static_field = is_static;
    const auto owner = declaring_type(*this, token);
    // Native integer slots are numeric instance data, never raw addresses.
    // Accept the same local auto-layout classes on both pointer widths.
    const auto& declaring = classes.at(owner);
    const bool byref_owner = !is_static && !declaring.generic && declaring.value_type &&
                             byref_like_attribute(image, tables, owner, [](uint32_t) {});
    slots.byref_field = byref_owner;
    // Only a local vector of an exact value TypeDef can be projected into
    // this image's static storage. The verifier checks its nested root layout.
    if (is_static && !declaring.generic && !declaring.is_interface && !declaring.value_type &&
        shape.kind == Element::SzArray && shape.children.size() == 1 &&
        shape.children.front().kind == Element::ValueType && shape.children.front().type_token >> 24 == 2)
        slots.struct_arrays = true;
    const bool static_objects = is_static && !declaring.generic && !declaring.is_interface &&
                                !declaring.value_type && Shape(*this, range).end({6, 0x1d, 0x1c});
    const bool plain_class = declaring.instance_supported && !declaring.delegate &&
                             !declaring.is_interface && !(declaring.abstract && declaring.sealed);
    // A StringPool vector handle fits the same traced 32-bit field slot used
    // for generic string[] fields. Keep struct, open and interface layouts out.
    const bool string_vector = (is_static || plain_class) && !declaring.generic &&
                               !declaring.is_interface && !declaring.value_type &&
                               Shape(*this, range).end({6, 0x1d, 0x0e});
    const bool narrow_static = is_static && (flags & 0x20u) && !declaring.generic &&
        !declaring.value_type && !declaring.is_interface &&
        ((shape.kind >= Element::Boolean && shape.kind <= Element::U2) || shape.kind == Element::U4);
    if (((shape.kind == Element::NativeInt || shape.kind == Element::NativeUInt) &&
         (is_static || declaring.generic || (!declaring.value_type && !plain_class))) ||
        (shape.kind == Element::ValueType &&
         (runtime(*this, shape.type_token, "IntPtr") || runtime(*this, shape.type_token, "UIntPtr")))) {
        unsupported(shape.file_offset, "unsupported native integer field");
    }
    // ValuePool slots can retain checked heap vectors but never a
    // separate value-array descriptor. Resolve local elements through
    // the same visibility and generic checks as class fields.
    const bool value_vector = declaring.value_type && shape.kind == Element::SzArray;
    if (!is_static && !declaring.generic && ((!declaring.value_type && plain_class) || value_vector)) {
        slots.struct_arrays = !value_vector && shape.kind == Element::SzArray && shape.children.size() == 1 &&
                              shape.children.front().kind == Element::ValueType;
        if (shape.kind == Element::SzArray) {
            Shape source(*this, range);
            const auto vector = source.take({6}) ? root_bind::read_wrapper_vector(source) : Type{};
            const bool objects = value_vector ? Shape(*this, range).end({6, 0x1d, 0x1c}) :
                shape.children.size() == 1 && shape.children.front().kind == Element::Object;
            if ((vector != Type{} && source.end()) || objects) {
                if (flags & 0x7140u) unsupported(range.offset, "unsupported reference vector field flags");
                return {vector != Type{} ? vector : Type{Kind::ObjectArray}, owner, false, (flags & 0x20u) != 0};
            }
        }
        const auto closed = declared_reference_field(*this, owner, shape);
        if (closed != Type{}) {
            if (flags & 0x7140u) unsupported(range.offset, "unsupported constructed field flags");
            return {closed, owner, false, (flags & 0x20u) != 0};
        }
    }
    if (is_static && !declaring.generic && !declaring.is_interface && !declaring.value_type) {
        const auto closed = declared_reference_field(*this, owner, shape);
        if (closed != Type{}) {
            if (flags & 0x7140u) unsupported(range.offset, "unsupported constructed field flags");
            return {closed, owner, true, (flags & 0x20u) != 0};
        }
    }
    Type result;
    Shape source(*this, range);
    const bool deferred = is_static && !declaring.value_type && !declaring.generic && !declaring.is_interface;
    auto list_field = source;
    uint32_t list_ref = 0;
    const auto task_field = [&]() -> Type {
        auto field = source;
        if ((is_static && !deferred) || !field.take({6})) return {};
        if (deferred) {
            const auto closed = take_async_result(field);
            if (closed.kind != Kind::Void && field.end()) return closed;
        }
        const auto closed = async_type(field, *this);
        return closed.kind == Kind::TaskSource && field.end() ? closed : Type{};
    };
    const auto scalar_field = shape.kind == Element::GenericInst ? task_field() : Type{};
    auto captured = source;
    const auto flow = !is_static && plain_class && !declaring.generic && !declaring.value_type &&
                      captured.take({6}) ? ambient::take_flow_reference(captured) : Type{};
    auto weak_source = source;
    Type wrapper;
    // Only exact same-image fields can carry a weak descriptor. In
    // particular, a DependentHandle retains its invocation ownership.
    const bool weak_field = !declaring.generic && (is_static || plain_class || declaring.value_type);
    // A local heap object may retain the same invocation's List<Int32> handle.
    // Require the closed class in the exact collection facade. Keep static,
    // value-type and open owning types outside this projection.
    if (!is_static && plain_class && !declaring.generic && !declaring.value_type &&
        list_field.take({6, 0x15, 0x12}) && list_field.type_ref(list_ref) &&
        list_type_ref(*this, list_ref, false) && list_field.end({1, 8})) {
        result = {Kind::IntList};
    } else if (!declaring.generic && !declaring.value_type && (is_static || plain_class) &&
               shape.kind == Element::GenericInst && shape.children.size() == 2 &&
               shape.children[0].kind == Element::Class &&
               linear_container_kind(*this, shape.children[0].type_token) == Kind::IntSortedSet &&
               (shape.children[1].kind == Element::I4 || shape.children[1].kind == Element::String)) {
        result = shape.children[1].kind == Element::I4 ? Type{Kind::IntSortedSet} : Type{Kind::SortedSet, 14u};
    } else if (flow.kind != Kind::Void && captured.end()) {
        result = flow;
    } else if (weak_field && shape.kind == Element::Class && runtime(*this, shape.type_token, "WeakReference")) {
        result = root_bind::untyped;
    } else if (weak_field && shape.kind == Element::GenericInst && weak_source.take({6}) &&
               root_bind::closed(weak_source, wrapper) && weak_source.end() && wrapper.kind == Kind::WeakTarget) {
        result = wrapper;
    } else if (!is_static && plain_class && !declaring.generic && !declaring.value_type &&
               shape.kind == Element::GenericInst) {
        auto lazy_field = source;
        Type lazy_type;
        if (lazy_field.take({6}) && lazy_parse_type(*this, lazy_field, lazy_type) && lazy_field.end()) {
            result = lazy_type;
        } else if (scalar_field.kind != Kind::Void) {
            result = scalar_field;
        } else {
            result = slots.slot();
            slots.finish();
        }
    } else if (!is_static && source.take({6, 0x12}) && source.runtime("TaskCompletionSource", "System.Threading.Tasks") &&
        source.end()) {
        result = {Kind::TaskSource, 1};
    } else if (scalar_field.kind != Kind::Void) {
        result = scalar_field;
    } else if (!declaring.generic && !declaring.value_type && (is_static || plain_class) &&
               shape.kind == Element::Class && (shape.type_token >> 24) == 1 &&
               sync_primitive::identity(*this, shape.type_token & rid_mask) == sync_primitive::ActiveThread) {
        result = {Kind::SyncPrimitive, sync_primitive::ActiveThread};
    } else if (!declaring.generic && !declaring.value_type && (is_static || plain_class) &&
               shape.kind == Element::Class && stopwatch_type_ref(*this, shape.type_token)) {
        result = {Kind::Stopwatch};
    } else if (!is_static && !declaring.generic && (plain_class || declaring.value_type) &&
               ((shape.kind >= Element::Boolean && shape.kind <= Element::U2) || shape.kind == Element::U4)) {
        // The declaring FieldDef supplies the storage width independently of
        // the receiver's runtime class. Preserve it across the I4 projection.
        result = {Kind::I32, static_cast<uint32_t>(shape.kind)};
    } else if (narrow_static) {
        // The defining .cctor stores I4 on the evaluation stack. Keep the
        // same storage tag as the MemberRef used by another assembly.
        result = {Kind::I32};
    } else if (static_objects) {
        result = {Kind::ObjectArray};
    } else if (string_vector) {
        result = {Kind::StringArray};
    } else if (is_static && !declaring.generic && !declaring.is_interface && shape.kind == Element::Class &&
               runtime(*this, shape.type_token, "MethodInfo", "System.Reflection")) {
        // Only plain static storage can own an image-qualified MethodInfo.
        result = {Kind::MethodInfo};
    } else if (shape.kind == Element::RequiredModifier) {
        // The entire field type has been decoded, including modifier order.
        // Only the exact facade type over a plain static I4 is admitted.
        if (!is_static || shape.children.size() != 1 || shape.children[0].kind != Element::I4 ||
            !runtime(*this, shape.type_token, "IsVolatile", "System.Runtime.CompilerServices")) {
            unsupported(shape.file_offset, "unsupported field modifier");
        }
        result = {Kind::I32};
    } else {
        result = slots.slot();
        slots.finish();
    }
    if (!is_static && wide_number(result.kind)) {
        // The declaring class may be an abstract base. Its layout must be
        // usable even though newobj requires a concrete derived receiver.
        const auto& info = classes.at(owner);
        const bool object = info.instance_supported && !(info.abstract && info.sealed);
        if (info.generic || (!info.value_type && !object)) {
            unsupported(range.offset, "unsupported wide instance field layout");
        }
    }
    const bool byref_span_field = byref_owner && (
        result.kind == Kind::Span || result.kind == Kind::ReadOnlySpan ||
        result.kind == Kind::ByteSpan || result.kind == Kind::ReadOnlyByteSpan ||
        result.kind == Kind::CharSpan || result.kind == Kind::ReadOnlyCharSpan ||
        result.kind == Kind::SingleSpan || result.kind == Kind::ReadOnlySingleSpan ||
        result.kind == Kind::NumericSpan || result.kind == Kind::ReadOnlyNumericSpan ||
        result.kind == Kind::ReadOnlyStringSpan || result.kind == Kind::ReadOnlyObjectSpan);
    if (result.kind == Kind::Struct && (result.token >> 24) == 2 &&
        byref_like_attribute(image, tables, result.token, [](uint32_t) {}) && !byref_owner) {
        throw ParseError{3, range.offset, "byref-like field requires byref-like struct owner"};
    }
    if ((flags & 0x7140) || result.kind == Kind::ByRef || result.kind == Kind::StructAddress ||
        result.kind == Kind::InlineBuffer || result.kind == Kind::InlineBufferAddress ||
        result.kind == Kind::PackedBits || result.kind == Kind::BoxQueue || result.kind == Kind::BoxStack ||
        result.kind == Kind::BitVector || result.kind == Kind::BitSection ||
        result.kind == Kind::NativeAddress ||
        result.kind == Kind::IntMap || result.kind == Kind::MapCursor || result.kind == Kind::IntPair ||
        result.kind == Kind::LinkedListEnumerator ||
        result.kind == Kind::IntPairArray ||
        result.kind == Kind::LegacyList || result.kind == Kind::LegacyView || result.kind == Kind::LegacyCollection ||
        result.kind == Kind::LegacyMap || result.kind == Kind::LegacyMapCursor || result.kind == Kind::LegacyEntry ||
        (!is_static && result.kind == Kind::Delegate &&
         ((result.token >> 24) == 27 || embedded_delegate(result.token)) &&
         (!classes.at(owner).instance_supported || classes.at(owner).generic || classes.at(owner).value_type ||
          (classes.at(owner).abstract && classes.at(owner).sealed))) ||
        (result.kind == Kind::Decimal && (is_static || !plain_class || declaring.generic ||
         declaring.value_type || shape.kind != Element::ValueType || !runtime(*this, shape.type_token, "Decimal"))) ||
        result.kind == Kind::Formattable ||
        result.kind == Kind::CompositeFormat || result.kind == Kind::ObjectSpan || result.kind == Kind::StringSpan ||
        (!byref_span_field && (
            result.kind == Kind::ReadOnlyObjectSpan || result.kind == Kind::ReadOnlyStringSpan ||
            result.kind == Kind::CharSpan || result.kind == Kind::ReadOnlyCharSpan ||
            result.kind == Kind::ByteSpan || result.kind == Kind::ReadOnlyByteSpan ||
            result.kind == Kind::SingleSpan || result.kind == Kind::ReadOnlySingleSpan ||
            result.kind == Kind::NumericSpan || result.kind == Kind::ReadOnlyNumericSpan ||
            result.kind == Kind::Span || result.kind == Kind::ReadOnlySpan)) ||
        result.kind == Kind::StringComparer || result.kind == Kind::CharMemory ||
        result.kind == Kind::ReadOnlyCharMemory ||
        result.kind == Kind::Builder || result.kind == Kind::Rune || result.kind == Kind::RuneAddress ||
        result.kind == Kind::HashCode || result.kind == Kind::HashCodeAddress ||
        result.kind == Kind::NullableInt || result.kind == Kind::Memory || result.kind == Kind::ReadOnlyMemory ||
        result.kind == Kind::I16Array || result.kind == Kind::U16Array ||
        result.kind == Kind::CharArray ||
        result.kind == Kind::CharAddress || (result.kind == Kind::ObjectArray && !static_objects) ||
        (result.kind == Kind::StringArray && !string_vector) ||
        result.kind == Kind::Segment || result.kind == Kind::StringSegment || result.kind == Kind::ByteArray ||
        result.kind == Kind::FieldHandle) {
        unsupported(range.offset, "unsupported field storage");
    }
    Field field{result, owner, is_static, (flags & 0x20) != 0};
    if (narrow_static || shape.kind == Element::I4 || shape.kind == Element::I8 || shape.kind == Element::U8 ||
        shape.kind == Element::R4 || shape.kind == Element::R8 ||
        shape.kind == Element::NativeInt || shape.kind == Element::NativeUInt)
        field.storage_element = static_cast<uint8_t>(shape.kind);
    return field;
}

}  // namespace novaclr::vm::typed
