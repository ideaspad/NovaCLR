#include "vm/typed/plan.h"
#include "vm/typed/linked_signature.h"
#include "vm/typed/list_value.h"
#include "vm/typed/calendar_types.h"
#include "vm/typed/handle_lifetime.h"
#include "vm/typed/data_container.h"
#include "vm/typed/assembly_context.h"
#include "vm/typed/io_record.h"
#include "vm/typed/network_option.h"
#include "vm/typed/claims.h"
#include "vm/typed/header_record.h"
#include "vm/typed/buffer_owner.h"
#include "vm/typed/service_option.h"
#include "vm/typed/attribute_bind.h"
#include "vm/typed/observer.h"
#include "vm/typed/custom_exception.h"
#include "vm/typed/dynamic_bind.h"
#include "vm/typed/rune.h"
#include "vm/typed/memory_manager.h"
#include "vm/typed/throw_bind.h"
#include "vm/typed/xml_value.h"

#include "bcl/net10/corelib.h"
#include "metadata/assembly_refs.h"
#include "metadata/method_identity.h"

#include <algorithm>
#include <cstddef>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "vm/typed/array_identity.h"
#include "vm/typed/dynamic_variance.h"

namespace novaclr::vm::typed {
namespace {

constexpr uint32_t type_ref = 0x01000000;
constexpr uint32_t type_def = 0x02000000;
constexpr uint32_t field_def = 0x04000000;
constexpr uint32_t method_def = 0x06000000;
constexpr uint32_t rid_mask = 0x00ffffff;
constexpr uint32_t max_depth = 64;
constexpr uint32_t max_definitions = 262144;

// Normalize only TypeRefs rooted at this Module. The catalog is built
// lazily and never receives another image, even for a matching simple name.
class HierarchyTokens {
public:
    explicit HierarchyTokens(const Module& module) : module_(module) {}

    uint32_t resolve(uint32_t coded) {
        if (!coded) return 0;
        // Tables has already checked the TypeDefOrRef tag and RID.
        constexpr uint32_t tags[] = {type_def, type_ref, 0x1b000000};
        const auto row = coded >> 2;
        const auto token = tags[coded & 3u] | row;
        if ((coded & 3u) != 1) return token;
        auto scope = module_.tables.get(1, row, 0);
        if (scope != 4 && (scope & 3u) != 3) return token;
        const auto [entry, added] = aliases_.emplace(token, token);
        if (!added) return entry->second;
        // Leave external nested names opaque, including ModuleRef roots.
        // The path reader diagnoses a cyclic or over-depth local chain.
        for (uint32_t i = 0; i < max_depth && (scope & 3u) == 3; ++i) {
            scope = module_.tables.get(1, scope >> 2, 0);
        }
        if (scope != 4 && (scope & 3u) != 3) return token;
        const auto path = metadata::read_reference_path(module_.tables, token);
        if (path.type.size() > remaining_) {
            throw metadata::ParseError{7, module_.tables.offset(1, row, 0), "hierarchy name budget"};
        }
        remaining_ -= path.type.size();
        if (path.assembly_ref) return token;
        if (identity_.empty()) {
            identity_ = metadata::read_assembly_identity(module_.pe, module_.tables);
            catalog_.add(module_.pe, module_.tables, &module_.image);
        }
        entry->second = type_def | catalog_.resolve(identity_, path.type).type_rid;
        return entry->second;
    }

private:
    const Module& module_;
    metadata::AssemblyCatalog catalog_;
    std::string identity_;
    std::map<uint32_t, uint32_t> aliases_;
    size_t remaining_ = 64u * 1024u * 1024u;
};

std::string_view system_name(const Module& module, uint32_t token,
                             std::map<uint32_t, bool>& corelib_refs) {
    const auto& tables = module.tables;
    const uint32_t rid = token & rid_mask;
    if ((token & ~rid_mask) != type_ref || rid == 0 || rid > tables.count(1)) {
        return {};
    }
    const auto name = tables.string(tables.get(1, rid, 1));
    if (name.find('.') != std::string_view::npos) return {};
    if (bcl::net10::is_runtime_ref(tables, rid, module.image.bytes, "System", name)) return name;

    // Reflection.Emit can name System.Object in CoreLib with a full public
    // key. Recognize only this direct base and canonicalize each scope once.
    if (name != "Object" || tables.string(tables.get(1, rid, 2)) != "System") return {};
    const auto scope = tables.get(1, rid, 0);
    const auto assembly = scope >> 2;
    if ((scope & 3u) != 2 || !assembly || assembly > tables.count(35) ||
        tables.string(tables.get(35, assembly, 6)) != "System.Private.CoreLib") {
        return {};
    }
    const auto [entry, added] = corelib_refs.try_emplace(assembly);
    if (added) {
        entry->second = metadata::token_reference_identity(module.pe, tables, assembly) == linked_core_identity;
    }
    return entry->second ? name : std::string_view{};
}

void index_members(Module& module, uint32_t rid, Class& info) {
    const auto& tables = module.tables;
    const uint32_t owner = type_def | rid;
    const auto end = [&](size_t column, size_t table) {
        return rid == tables.count(2) ? tables.count(table) + 1 : tables.get(2, rid + 1, column);
    };
    const uint32_t field_end = end(4, 4);
    for (uint32_t row = tables.get(2, rid, 4); row < field_end; ++row) {
        module.owners.emplace(field_def | row, owner);
    }
    const uint32_t method_end = end(5, 6);
    for (uint32_t row = tables.get(2, rid, 5); row < method_end; ++row) {
        const auto& method = module.image.methods[row - 1];
        if (method.token != (method_def | row)) {
            throw metadata::ParseError{3, tables.offset(6, row, 0), "inconsistent MethodDef identity"};
        }
        module.owners.emplace(method.token, owner);
        if (method.name != ".cctor") {
            continue;
        }
        constexpr uint32_t initializer_flags = 0x0010 | 0x0800 | 0x1000;
        const auto sig = tables.blob(tables.get(6, row, 4));
        const auto& bytes = module.image.bytes;
        if (info.initializer || (method.flags & initializer_flags) != initializer_flags ||
            sig.size != 3 || bytes[sig.offset] != 0 || bytes[sig.offset + 1] != 0 ||
            bytes[sig.offset + 2] != 1) {
            throw metadata::ParseError{3, tables.offset(6, row, 3), "invalid or duplicate type initializer"};
        }
        info.initializer = method.token;
    }
}

void index_interfaces(Module& module, HierarchyTokens& tokens) {
    const auto& tables = module.tables;
    for (uint32_t row = 1; row <= tables.count(9); ++row) {
        const uint32_t owner = type_def | tables.get(9, row, 0);
        const uint32_t target = tokens.resolve(tables.get(9, row, 1));
        if ((target & ~rid_mask) != type_def) {
            continue; // External or instantiated contracts require separate binding.
        }
        const Class& contract = module.classes.at(target);
        if (owner == target || !contract.is_interface || contract.generic) {
            throw metadata::ParseError{3, tables.offset(9, row, 1), "invalid local interface target"};
        }
        module.classes.at(owner).interfaces.push_back(target);
    }
}

// Postorder over local base classes and InterfaceImpl edges. Until a node is
// complete its interface list holds direct edges only. Afterwards it is the
// sorted unique closure shared by signature checks, dispatch and type tests.
void validate_hierarchy(Module& module) {
    constexpr uint32_t visiting = UINT32_MAX;
    size_t remaining = 1024u * 1024u; // Count copied tokens even for repeated diamond paths.
    struct Frame {
        uint32_t token;
        size_t next;
    };
    std::vector<uint32_t> depth(module.classes.size() + 1);
    std::vector<Frame> path;
    for (const auto& entry : module.classes) {
        if (depth[entry.first & rid_mask] != 0) {
            continue;
        }
        path.push_back({entry.first, 0});
        depth[entry.first & rid_mask] = visiting;
        while (!path.empty()) {
            auto& frame = path.back();
            const uint32_t rid = frame.token & rid_mask;
            Class& info = module.classes.at(frame.token);
            const size_t offset = module.tables.offset(2, rid, 3);
            if (frame.next <= info.interfaces.size()) {
                const uint32_t edge = frame.next == 0 ? info.base : info.interfaces[frame.next - 1];
                ++frame.next;
                if ((edge & ~rid_mask) != type_def) {
                    continue;
                }
                auto& state = depth[edge & rid_mask];
                if (state == visiting) {
                    throw metadata::ParseError{3, offset, "cyclic class or interface inheritance"};
                }
                if (state == 0) {
                    if (path.size() == max_depth) {
                        throw metadata::ParseError{7, offset, "type inheritance depth"};
                    }
                    state = visiting;
                    path.push_back({edge, 0});
                }
                continue;
            }
            path.pop_back();
            depth[rid] = 1;
            auto& contracts = info.interfaces;
            std::sort(contracts.begin(), contracts.end());
            if (std::adjacent_find(contracts.begin(), contracts.end()) != contracts.end()) {
                throw metadata::ParseError{3, offset, "duplicate InterfaceImpl"};
            }
            const auto inherit = [&](uint32_t token) {
                depth[rid] = std::max(depth[rid], 1u + depth[token & rid_mask]);
                const auto& inherited = module.classes.at(token).interfaces;
                if (inherited.size() > remaining) {
                    throw metadata::ParseError{7, offset, "interface closure limit"};
                }
                remaining -= inherited.size();
                contracts.insert(contracts.end(), inherited.begin(), inherited.end());
            };
            const size_t direct = contracts.size();
            for (size_t i = 0; i < direct; ++i) {
                inherit(contracts[i]);
            }
            if ((info.base & ~rid_mask) == type_def) {
                const Class& parent = module.classes.at(info.base);
                if (parent.is_interface || parent.sealed || parent.generic || info.base == (type_def | 1)) {
                    throw metadata::ParseError{3, offset, "invalid local base class"};
                }
                inherit(info.base);
                info.instance_supported = info.instance_supported && parent.instance_supported;
            }
            if (depth[rid] > max_depth) {
                throw metadata::ParseError{7, offset, "type inheritance depth"};
            }
            std::sort(contracts.begin(), contracts.end());
            contracts.erase(std::unique(contracts.begin(), contracts.end()), contracts.end());
        }
    }
}

bool is_reference(Kind kind) {
    return kind == Kind::Object || kind == Kind::Array || kind == Kind::Delegate ||
           kind == Kind::String || kind == Kind::Exception;
}

}  // namespace

Module::Module(const Image& source) : image(source), pe(source.bytes), tables(pe) {
    if (tables.count(6) != source.methods.size()) {
        throw metadata::ParseError{3, tables.count_offset(6), "inconsistent MethodDef count"};
    }
    for (size_t table : {2u, 4u, 6u, 9u}) {
        if (tables.count(table) > max_definitions) {
            throw metadata::ParseError{7, tables.count_offset(table), "typed definition limit"};
        }
    }
    HierarchyTokens tokens(*this);
    // Many classes can refer to one TypeRef. Scan its strings only once.
    std::map<uint32_t, std::string_view> external_bases;
    std::map<uint32_t, bool> corelib_refs;
    for (uint32_t rid = 1; rid <= tables.count(2); ++rid) {
        Class& info = classes[type_def | rid];
        const uint32_t flags = tables.get(2, rid, 0);
        info.attributes = flags;
        info.abstract = (flags & 0x0080u) != 0;
        info.sealed = (flags & 0x0100u) != 0;
        info.base = tokens.resolve(tables.get(2, rid, 3));
        info.is_interface = (flags & 0x0020u) != 0;
        if (info.is_interface && (!info.abstract || info.sealed || info.base != 0)) {
            throw metadata::ParseError{3, tables.offset(2, rid, 0), "invalid interface definition"};
        }
        // Exclude non-auto layout, interfaces and imported types. Unrelated
        // value types and external bases stay indexed but cannot be allocated.
        info.instance_supported = rid != 1 && (flags & 0x1038u) == 0;
        if ((info.base & ~rid_mask) != type_def) {
            const auto [base, added] = external_bases.try_emplace(info.base);
            if (added) {
                base->second = system_name(*this, info.base, corelib_refs);
            }
            info.delegate = base->second == "MulticastDelegate";
            info.extends_object = base->second == "Object";
            info.handle_base = handle_base(*this, info.base);
            // This marks a candidate for value storage, never a heap class.
            // Verify the actual field layout only for reachable types.
            const uint32_t layout = flags & 0x18u;
            info.value_type = rid != 1 && base->second == "ValueType" && info.sealed &&
                !info.abstract && !(flags & 0x1000u) && (layout == 0x08u || layout == 0x10u);
            info.instance_supported = info.instance_supported &&
                (base->second == "Object" || dynamic_detail::named(*this, info.base, "DynamicObject") ||
                 dynamic_binder_base(*this, info.base) || custom_constant_type(*this, info.base) ||
                 (info.sealed && !info.abstract && concrete_encoding(*this, info.base)) ||
                 base->second == "FormattableString" || base->second == "StringComparer" ||
                 (info.sealed && !info.abstract &&
                  (info.handle_base != HandleBase::None ||
                   memory_manager_base(*this, info.base) || trace_listener_type(*this, info.base) ||
                   io_record::stream_base(*this, info.base))) ||
                 ((info.base >> 24) == 1 && loader_context_ref(*this, info.base & rid_mask)));
            if (info.delegate && (!info.sealed || info.abstract)) {
                throw metadata::ParseError{3, tables.offset(2, rid, 0), "invalid delegate flags"};
            }
        }
        index_members(*this, rid, info);
    }
    for (uint32_t row = 1; row <= tables.count(41); ++row) {
        classes.at(type_def | tables.get(41, row, 0)).enclosing = type_def | tables.get(41, row, 1);
    }
    for (uint32_t row = 1; row <= tables.count(15); ++row) {
        classes.at(type_def | tables.get(15, row, 2)).instance_supported = false;
    }
    for (uint32_t row = 1; row <= tables.count(16); ++row) {
        const uint32_t owner = owners.at(field_def | tables.get(16, row, 1));
        classes.at(owner).instance_supported = false;
    }
    for (uint32_t row = 1; row <= tables.count(42); ++row) {
        const uint32_t owner = tables.get(42, row, 2);
        if ((owner & 1u) == 0) {
            Class& info = classes.at(type_def | (owner >> 1));
            info.generic = true;
            info.instance_supported = false;
            info.value_type = false;
        }
    }
    index_interfaces(*this, tokens);
    validate_hierarchy(*this);
    index_observer_contracts(*this);
}

bool allowed_instance(const Module& module, uint32_t owner) {
    const auto found = module.classes.find(owner);
    return found != module.classes.end() && found->second.instance_supported && !found->second.abstract;
}

bool Module::assignable(Type expected, Type actual) const {
    // Covariance only widens the static view. Storage still enforces the
    // actual element identity when the callee writes through Object[].
    if (reference_matrix(expected) && reference_matrix(actual)) {
        if (matrix_type_rank(expected) != matrix_type_rank(actual)) return false;
        if (object_matrix(expected)) return true;
        return !object_matrix(actual) && vector_assignable(*this, reference_matrix_element(expected.token),
                                                          reference_matrix_element(actual.token));
    }
    if (expected == Type{Kind::ObjectArray} && actual == Type{Kind::StringArray}) {
        return true;
    }
    if (expected.kind == Kind::Object && (expected.token >> 24) == 27 &&
        dynamic_variance::array_type_implements(*this, expected.token, actual)) {
        return true;
    }
    if (expected.kind == Kind::ObjectArray && typed_reference_vector(actual)) {
        if (!expected.token) return true;
        const auto source = reference_element(actual.token);
        const auto target = named_vector_element(expected.token);
        return expected == actual || (target && vector_assignable(*this, target, source));
    }
    if (expected.kind == Kind::Object && actual.kind == Kind::Object && closed_identity(actual.token)) {
        return !expected.token || local_interface_match(classes, expected.token, actual.token);
    }
    if (expected == Type{Kind::EndPoint} && endpoint_kind(actual.kind) && !actual.token) return true;
    if (expected.kind == Kind::AssemblyEnumerable && actual.kind == Kind::AssemblyArray) {
        if (expected.token != actual.token || (expected.token >> 24) != 1) return false;
        const auto row = expected.token & 0xffffffu;
        return loader_context_ref(*this, row) || runtime_type(*this, row, "Assembly", "System.Reflection");
    }
    if (actual == expected) {
        return true;
    }
    if (expected.kind == Kind::RegexReference && expected.token <= 6) {
        if (actual.kind == Kind::Null) return true;
        // Match derives from Group, and Group derives from Capture.
        return actual.kind == Kind::RegexReference && actual.token >= 1 &&
               actual.token < expected.token && expected.token <= 3;
    }
    if (expected.kind == Kind::ClaimsReference) return claims::assignable(expected, actual);
    if (expected.kind == Kind::BufferOwner && expected.token < buffer_owner::invalid)
        return buffer_owner::assignable(expected, actual);
    if (expected.kind == Kind::XmlSettings && actual.kind == Kind::XmlSettings)
        return xml_settings_assignable(expected.token, actual.token);
    if (expected == Type{Kind::LegacyDaylight} || expected == Type{Kind::LegacyZone}) return actual.kind == Kind::Null;
    if (expected.kind == Kind::CalendarReference && expected.token < calendars::Count) {
        if (expected.token == calendars::EastAsian && actual.kind == Kind::CalendarReference &&
            calendars::lunisolar(actual.token)) return true;
        return actual.kind == Kind::Null || (!expected.token && actual.kind == Kind::CalendarReference &&
                                            actual.token < calendars::Count);
    }
    if (expected.kind == Kind::JsonNode && expected.token >= 1 && expected.token <= 4)
        return actual.kind == Kind::Null || (expected.token == 1 && actual.kind == Kind::JsonNode &&
                                             actual.token >= 2 && actual.token <= 4);
    if (expected.kind == Kind::DataContainer && actual.kind == Kind::DataContainer)
        return relational::assignable(expected.token, actual.token);
    if (expected == Type{Kind::StringInfo} || expected == Type{Kind::TextElementEnumerator} ||
        expected == Type{Kind::IdnMapping}) return actual.kind == Kind::Null;
    if (expected.kind == Kind::WebEncoder && expected.token <= 4)
        return actual.kind == Kind::Null || (!expected.token && actual.kind == Kind::WebEncoder &&
                                             actual.token >= 1 && actual.token <= 3);
    if (expected == Type{Kind::UnicodeRangeArray}) return actual.kind == Kind::Null;
    if (expected.kind == Kind::IoRecord) {
        if (header_record::valid(expected.token)) return header_record::assignable(expected, actual);
        if (expected.token == network_option::PartBase && actual.kind == Kind::IoRecord)
            return actual.token >= network_option::MailAttachment && actual.token <= network_option::MailResource;
        if (service_option::valid(expected.token)) return service_option::assignable(expected, actual);
        if (expected == io_record::field_parser) return actual.kind == Kind::Null;
        if (io_record::pipe_io::valid(expected)) return actual.kind == Kind::Null;
        if (io_record::resources::valid(expected)) return io_record::resources::assignable(expected, actual);
        if (io_record::tar::valid(expected))
            return actual.kind == Kind::Null || (io_record::tar::entry(actual) &&
                (expected == io_record::tar::base || (expected == io_record::tar::posix && actual.token >= 513)));
        if (expected.token == network_option::header_values && actual == Type{Kind::StringArray}) return true;
        if (actual.kind == Kind::IoRecord) {
            if (network_option::header_base(expected.token, actual.token)) return true;
            if (expected.token == network_option::Content && network_option::http_content(actual.token)) return true;
            if (expected.token == network_option::BytesBody && actual.token == network_option::TextBody) return true;
            if (expected.token == network_option::Multipart && actual.token == network_option::FormData) return true;
            if (expected.token == network_option::BaseHeaders && actual.token == network_option::ContentHeaders)
                return true;
        }
        if (expected.token == network_option::BaseHeaders && actual.kind == Kind::IoRecord &&
            (actual.token == network_option::RequestHeaders || actual.token == network_option::ReplyHeaders))
            return true;
        if (network_option::valid(expected.token)) return actual.kind == Kind::Null;
        if (expected == io_record::stream_type && actual.kind == Kind::Object) {
            const auto found = classes.find(actual.token);
            return found != classes.end() && found->second.instance_supported &&
                   io_record::stream_base(*this, found->second.base);
        }
        return expected.token >= 1 && expected.token <= 22 &&
               (actual.kind == Kind::Null || (expected.token == 5 && actual == Type{Kind::IoRecord, 6}) ||
                (expected.token == 7 && actual == Type{Kind::IoRecord, 8}) ||
                (expected.token == 7 && actual == Type{Kind::IoRecord, 20}) ||
                (expected.token == 9 && actual == Type{Kind::IoRecord, 21}) ||
                (expected.token == 9 && actual == Type{Kind::IoRecord, 10}) ||
                (expected.token == 11 && actual.kind == Kind::IoRecord &&
                 (actual.token == 12 || actual.token == 22 || (actual.token >= 15 && actual.token <= 17))));
    }
    if (actual.kind == Kind::Null) {
        return is_reference(expected.kind) || expected.kind == Kind::Attribute ||
               expected.kind == Kind::DataContainer ||
               expected.kind == Kind::DbCommon ||
               expected.kind == Kind::RuntimeType || expected.kind == Kind::InvariantCulture ||
               expected.kind == Kind::CompositeFormat || expected.kind == Kind::RangeArray ||
               expected.kind == Kind::MethodInfo || expected.kind == Kind::CompareInfo ||
               expected.kind == Kind::Formattable || expected.kind == Kind::ComponentEvent ||
               expected.kind == Kind::SafeSerializationEvent || expected.kind == Kind::CancelSource ||
               expected.kind == Kind::TraceListeners || expected.kind == Kind::IntEnumerable ||
               expected.kind == Kind::VbCollection ||
               expected.kind == Kind::BasicError ||
               expected.kind == Kind::DesignCommand ||
               expected.kind == Kind::DesignService ||
               expected.kind == Kind::Validation || expected.kind == Kind::ValidationRules ||
               expected.kind == Kind::RuleData || expected.kind == Kind::IdentityArray ||
               expected.kind == Kind::MaskedText || expected.kind == Kind::TypeConverter ||
               expected.kind == Kind::ConverterValues ||
               expected.kind == Kind::CertificateData || expected.kind == Kind::CertificateArray ||
               expected == Type{Kind::DateFormatInfo} ||
               expected == Type{Kind::DateZoneInfo} ||
               expected == Type{Kind::ZoneRule} || expected == Type{Kind::ZoneRuleArray} ||
               expected == Type{Kind::TimeSpanArray} || expected == Type{Kind::DecimalArray} ||
               expected.kind == Kind::XmlSettings ||
               expected.kind == Kind::ProcessStartInfo ||
               codec_stream_kind(expected.kind) ||
               expected.kind == Kind::EncoderFallback || expected.kind == Kind::DecoderFallback ||
               expected.kind == Kind::Encoding || expected.kind == Kind::UnicodeRange ||
               endpoint_kind(expected.kind) || expected.kind == Kind::IPAddress || expected.kind == Kind::HttpMethod ||
               expected.kind == Kind::SocketAddress ||
               expected.kind == Kind::PhysicalAddress ||
               expected.kind == Kind::JsonNaming ||
               expected.kind == Kind::JsonDoc ||
               expected.kind == Kind::JsonWriter ||
               expected.kind == Kind::IntOrdered ||
               expected.kind == Kind::TaskValue || expected.kind == Kind::TaskArray || expected.kind == Kind::TaskSource ||
               expected.kind == Kind::IntList || expected.kind == Kind::IntStack || expected.kind == Kind::IntQueue ||
               expected.kind == Kind::StringQueue || expected.kind == Kind::ObjectQueue ||
               expected.kind == Kind::IntSortedSet || expected.kind == Kind::IntHashSet ||
               expected.kind == Kind::IntArrayBuilder ||
               expected.kind == Kind::IntCollection || expected.kind == Kind::IntSortedList ||
               expected.kind == Kind::LinkedPriorityQueue ||
               expected.kind == Kind::IntStringSortedList || expected.kind == Kind::StringIntSortedList ||
               expected.kind == Kind::IntImmutableList || expected.kind == Kind::IntImmutableBuilder ||
               expected.kind == Kind::StringList || expected.kind == Kind::Uri || expected.kind == Kind::UriBuilder ||
               expected.kind == Kind::SerializationInfo || expected.kind == Kind::FormatterConverter ||
               expected.kind == Kind::AssemblyArray || expected.kind == Kind::AssemblyEnumerable ||
               expected.kind == Kind::StrongBox || expected.kind == Kind::BooleanArray ||
               expected.kind == Kind::BooleanList || expected.kind == Kind::SearchChars ||
               expected.kind == Kind::SearchStrings ||
               expected.kind == Kind::StringComparer || expected.kind == Kind::CharEnumerator ||
               expected.kind == Kind::ITuple || expected.kind == Kind::LongArray ||
               expected.kind == Kind::SystemArray || expected.kind == Kind::ReadOnlyArray ||
               expected.kind == Kind::ArrayEnumerator || expected.kind == Kind::ExceptionData ||
               expected.kind == Kind::ExceptionMethod ||
               expected.kind == Kind::I16Array || expected.kind == Kind::U16Array ||
               expected.kind == Kind::CharArray || expected.kind == Kind::ObjectArray ||
               expected.kind == Kind::StringArray || expected.kind == Kind::ExceptionArray ||
               expected.kind == Kind::ExceptionDispatch || expected.kind == Kind::ExceptionList ||
               expected.kind == Kind::ExceptionEvent || expected.kind == Kind::UnhandledEvent ||
               expected.kind == Kind::AsyncResult || expected.kind == Kind::AssemblyContext ||
               expected.kind == Kind::DynamicHandle ||
               expected.kind == Kind::Tuple || expected.kind == Kind::DelegateArray ||
               expected.kind == Kind::StructArray || expected.kind == Kind::Builder ||
               expected.kind == Kind::ByteArray || expected.kind == Kind::AppDomain ||
               expected.kind == Kind::FieldInfo || expected.kind == Kind::FieldInfoArray ||
               expected.kind == Kind::ReflectedProperty || expected.kind == Kind::ReflectedEvent ||
               expected.kind == Kind::ReflectedCtor || expected.kind == Kind::MemberArray ||
               expected.kind == Kind::Stopwatch;
    }
    if (expected.kind == Kind::Object && expected.token == 0) {
        if (actual.kind == Kind::Array && actual.token) return false;
        return is_reference(actual.kind) || actual.kind == Kind::Stopwatch ||
               actual.kind == Kind::LinkedPriorityQueue;
    }
    if (expected == Type{Kind::IntEnumerable}) {
        return actual == Type{Kind::Array} || actual == Type{Kind::IntList} || actual == Type{Kind::ReadOnlyArray} ||
               actual == Type{Kind::IntOrdered} || (!actual.token && linear_container(actual.kind));
    }
    if (expected == Type{Kind::ExceptionList, 1}) {
        return actual == Type{Kind::ExceptionArray} || actual.kind == Kind::ExceptionList;
    }
    if (expected == manager_type || expected == memory_owner_type || expected == pinnable_type) {
        if (actual == manager_type) return true;
        if (actual.kind != Kind::Object) return false;
        const auto found = classes.find(actual.token);
        return found != classes.end() && found->second.instance_supported &&
               memory_manager_base(*this, found->second.base);
    }
    if (expected == Type{Kind::ITuple} && actual.kind == Kind::Tuple) {
        return actual.token >= 1 && actual.token <= 21;
    }
    if (actual.kind != expected.kind) {
        return false;
    }
    if (expected.kind == Kind::Delegate) {
        return expected.token == 0;
    }
    if (expected.kind == Kind::Attribute) {
        return custom_constant_type(*this, expected.token) && date_constant_type(*this, actual.token);
    }
    if (expected.kind == Kind::Exception) {
        return exception_assignable(*this, expected.token, actual.token);
    }
    if (handle_assignable(*this, expected, actual)) return true;
    if (expected.kind == Kind::Object && actual.token != 0) {
        const auto source = classes.find(actual.token);
        if (source != classes.end()) {
            const auto& contracts = source->second.interfaces;
            if (std::binary_search(contracts.begin(), contracts.end(), expected.token)) {
                return true;
            }
        }
        uint32_t token = actual.token;
        for (uint32_t i = 0; i < max_depth; ++i) {
            const auto found = classes.find(token);
            if (found == classes.end()) {
                break;
            }
            if (observer_contract(found->second, expected)) return true;
            token = found->second.base;
            if (token == expected.token) {
                return true;
            }
        }
    }
    return false;
}

}  // namespace novaclr::vm::typed
