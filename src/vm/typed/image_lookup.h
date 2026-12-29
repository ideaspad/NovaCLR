#ifndef NOVACLR_VM_TYPED_IMAGE_LOOKUP_H
#define NOVACLR_VM_TYPED_IMAGE_LOOKUP_H

#include "metadata/user_string.h"
#include "vm/typed/appdomain.h"
#include "vm/typed/array_identity.h"
#include "vm/typed/guid_value.h"
#include "vm/typed/image_query.h"
#include "vm/typed/strings.h"
#include "vm/typed/type_attributes.h"
#include "vm/typed/registered_matrix.h"

#include <optional>
#include <vector>

namespace novaclr::vm::typed::image_query {

// Within the current image the module handle also identifies <Module> for
// RunModuleConstructor. Module.MetadataToken instead refers to the Module row.
constexpr uint32_t local_module = 0x02000001u;

class Lookup final {
public:
    const metadata::Tables& rows(const Image& image) { return tables(image); }
    const metadata::PeView& source(const Image& image) { return pe(image); }
    // Reflection enumerates metadata row order and returns a fresh array.
    // Resolving the corresponding payload is a separate operation.
    Number resource_names(const metadata::Tables& data, StringPool& strings) {
        const auto rows = data.count(40);
        if (rows > 65536) throw StorageError{7, "manifest resource count"};
        const auto array = strings.new_array(static_cast<int32_t>(rows));
        for (uint32_t rid = 1; rid <= rows; ++rid) {
            const auto name = data.string(data.get(40, rid, 2));
            consume(name.size() + 1);
            strings.set_element(array, static_cast<int32_t>(rid - 1), domain_metadata_string(strings, name));
        }
        return {Kind::StringArray, array};
    }

    uint32_t local_name(const Plan& plan, StringPool& strings, uint32_t token, properties::Id id) {
        const auto& parts = describe(plan, strings, token);
        if (id == properties::Id::Name) return parts.name;
        if (id == properties::Id::Namespace) return parts.space;
        return parts.full;
    }

    // GetNestedType and GetInterface both compare the simple name with
    // optional folding. Their namespace qualifier always matches exactly.
    bool matches_name(const Plan& plan, StringPool& strings, uint32_t token, std::u16string_view key, bool fold) {
        consume(key.size());
        const auto& parts = describe(plan, strings, token);
        if (const auto dot = key.rfind(u'.'); dot != key.npos) {
            if (!parts.space || key.substr(0, dot) != strings.text(parts.space)) return false;
            key.remove_prefix(dot + 1);
        }
        const auto& name = strings.text(parts.name);
        consume(name.size());
        return !compare_char_text(name, key, fold);
    }

    bool byref_like(const Plan& plan, uint32_t token) {
        const auto& type = plan.classes.at(token);
        if (!type.value_type && !type.generic) return false;
        const auto& data = tables(*plan.image);
        return byref_like_attribute(*plan.image, data, token, [this](uint32_t n) { consume(n); });
    }

    static uint32_t qualify(StringPool& strings, uint32_t assembly, uint32_t type) {
        std::u16string result;
        if (type) result = strings.text(type);
        result += u", ";
        if (assembly) result += strings.text(assembly);
        return strings.create(result);
    }

    Number invoke(const Call& call, uint32_t receiver, uint32_t first, uint32_t second, uint32_t third,
                  const Plan& plan, StringPool& strings, GuidValues& guids, const Image* foreign = nullptr,
                  std::vector<uint32_t>* dimensions = nullptr) {
        const auto op = static_cast<Op>(call.id);
        const auto& image = foreign ? *foreign : *plan.image;
        const auto module = foreign ? receiver : local_module;
        const auto count = call.signature.parameters.size();
        if (call.signature.instance) {
            if (!receiver) throw StorageError{6, "System.NullReferenceException"};
            // A foreign manifest module shares its assembly's stable ID.
            // Token and type lookups need an image-local cache. Stream-loaded
            // modules use their own slot before reaching this projection.
            if ((call.owner.kind == Kind::AssemblyContext && receiver != embedded_assembly &&
                 (!foreign || (op != Op::ManifestModule && op != Op::FindModule))) ||
                (call.owner.kind == Kind::RuntimeModule && receiver != local_module &&
                 (!foreign || (op != Op::ModuleAssembly && op != Op::ModuleName &&
                               op != Op::ModuleScopeName && op != Op::ModuleId && op != Op::ModuleToken))))
                throw StorageError{5, "metadata query for foreign image"};
        }
        switch (op) {
        case Op::CallingAssembly: return {Kind::AssemblyContext, embedded_assembly};
        case Op::MakeArray: {
            // Compare the full identity. A local TypeDef may share the low bits of a primitive Kind.
            const auto element = properties::identity(plan, receiver);
            for (const auto& item : array_identities) {
                if (element == static_cast<uint32_t>(item.element_kind)) {
                    return {Kind::RuntimeType, array_vector_id(item)};
                }
            }
            if (element == static_cast<uint32_t>(Kind::Decimal)) return {Kind::RuntimeType, static_cast<uint32_t>(Kind::DecimalArray)};
            if (element == static_cast<uint32_t>(Kind::TimeSpan)) return {Kind::RuntimeType, static_cast<uint32_t>(Kind::TimeSpanArray)};
            if (element == static_cast<uint32_t>(Kind::RangeValue)) return {Kind::RuntimeType, static_cast<uint32_t>(Kind::RangeArray)};
            if (closed_identity(element) && !closed_rank(element)) {
                if (byref_like(plan, closed_definition(element))) throw StorageError{5, "byref-like array element"};
                return {Kind::RuntimeType, element + (1u << 24)};
            }
            if (const auto local_type = plan.classes.find(element); local_type != plan.classes.end()) {
                const auto vector = local_reference_vector(plan.classes, element);
                if (vector != Type{}) return {Kind::RuntimeType, vector.token};
            }
            if (const auto local_type = plan.classes.find(element);
                local_type != plan.classes.end() && local_type->second.value_type &&
                !local_type->second.generic && !byref_like(plan, element)) {
                return {Kind::RuntimeType, struct_array_handle({Kind::StructArray, element})};
            }
            throw StorageError{5, "unprojected array type"};
        }
        case Op::ArrayRank: {
            if (const auto* info = plan.dependencies && plan.image
                    ? plan.dependencies->reflected_generic(*plan.image, receiver) : nullptr; info && info->element)
                return {Kind::I32, info->rank ? info->rank : 1u};
            if (local_vector_element(receiver)) return {Kind::I32, 1};
            if (const auto rank = reference_matrix_rank(receiver)) return {Kind::I32, rank};
            if (const auto rank = registered_rank(receiver)) return {Kind::I32, rank};
            if (const auto rank = closed_rank(receiver)) return {Kind::I32, rank};
            if (struct_array_element(plan, receiver)) return {Kind::I32, struct_array_rank(receiver)};
            if (receiver == static_cast<uint32_t>(Kind::DecimalArray) ||
                receiver == static_cast<uint32_t>(Kind::TimeSpanArray) ||
                receiver == static_cast<uint32_t>(Kind::RangeArray)) return {Kind::I32, 1};
            if (!array_identity(receiver)) throw StorageError{6, "System.ArgumentException"};
            const auto rank = variable_rank(receiver);
            return {Kind::I32, rank ? rank : 1u};
        }
        case Op::StaticAssemblyOfType:
            if (!first) throw StorageError{6, "System.ArgumentNullException"};
            local(plan, first);
            return {Kind::AssemblyContext, embedded_assembly};
        case Op::AssemblyOfType:
            local(plan, receiver);
            return {Kind::AssemblyContext, embedded_assembly};
        case Op::ModuleAssembly: return {Kind::AssemblyContext, foreign ? receiver : embedded_assembly};
        case Op::QualifiedName:
            local(plan, receiver);
            return {Kind::String, qualify(strings, assembly_display_name(image, strings),
                                         describe(plan, strings, receiver).full)};
        case Op::Qualify: return {Kind::String, qualify(strings, first, second)};
        case Op::GenericPosition: case Op::GenericFlags:
            // This projection contains definitions and concrete types only.
            throw StorageError{6, "System.InvalidOperationException"};
        case Op::UnsupportedLegacy: throw StorageError{6, "System.PlatformNotSupportedException"};
        case Op::GlobalCache: case Op::ReflectionOnly: case Op::SecurityRules:
        case Op::IsResource: return {Kind::I32, 0};
        case Op::HostContext: return {Kind::I64, 0};
        case Op::FullyTrusted: return {Kind::I32, 1};
        case Op::ManifestModule: return {Kind::RuntimeModule, module};
        case Op::FindModule: {
            if (!first) throw StorageError{6, "System.ArgumentNullException"};
            const auto& name = strings.text(first);
            if (name.empty()) throw StorageError{6, "System.ArgumentException"};
            const auto module_name = domain_metadata_string(strings, image.module_name);
            return {Kind::RuntimeModule, compare_char_text(name, strings.text(module_name), true) == 0 ?
                                         module : 0u};
        }
        case Op::ModuleEqual: return {Kind::I32, first == second};
        case Op::ModuleNotEqual: return {Kind::I32, first != second};
        case Op::ModuleToken: return {Kind::I32, 1};
        case Op::ModuleName: case Op::ModuleScopeName:
            return {Kind::String, domain_metadata_string(strings, image.module_name)};
        case Op::ModuleId: return {Kind::GuidValue, guids.restore(image.mvid)};
        case Op::Nested:
            local(plan, receiver);
            return {Kind::RuntimeType, nested(plan, strings, receiver, first, count == 1 ? 16u : second)};
        case Op::FindInType: case Op::FindInAssembly: case Op::FindInModule:
            // Module.GetType(string, bool) takes ignoreCase. The corresponding
            // Type and Assembly overloads take throwOnError.
            if (op == Op::FindInModule && count == 2)
                return {Kind::RuntimeType, find(plan, strings, op, first, false, second != 0, dimensions)};
            return {Kind::RuntimeType, find(plan, strings, op, first, second != 0, third != 0, dimensions)};
        case Op::ResolveType: {
            const auto table = first >> 24;
            if (table != 1 && table != 2 && table != 27) throw StorageError{6, "System.ArgumentException"};
            const auto rid = first & 0xffffffu;
            if (!rid || rid > tables(image).count(table)) throw StorageError{6, "System.ArgumentOutOfRangeException"};
            if (first == local_module) throw StorageError{6, "System.ArgumentException"};
            local(plan, first);
            return {Kind::RuntimeType, first};
        }
        case Op::ResolveString: {
            if ((first >> 24) != 0x70) throw StorageError{6, "System.ArgumentException"};
            const auto& view = pe(image);
            try {
                const auto value = metadata::UserStringHeap(view).read(first, 0, 1u << 20);
                consume(value.size());
                return {Kind::String, strings.create(value)};
            } catch (const metadata::ParseError& e) {
                if (e.status == 7) throw StorageError{7, e.reason};
                throw StorageError{6, "System.ArgumentOutOfRangeException"};
            }
        }
        case Op::ResourceNames: return resource_names(tables(image), strings);
        case Op::RuntimeVersion: case Op::StreamVersion: return version(image, strings, op);
        }
        throw StorageError{3, "invalid image query"};
    }

private:
    struct Parts { uint32_t name = 0, space = 0, full = 0; };
    // Lazy so unrelated typed plans don't incur another metadata parse.
    std::optional<metadata::PeView> pe_;
    std::optional<metadata::Tables> tables_;
    std::map<uint32_t, Parts> names_;
    size_t remaining_ = 16u * 1024 * 1024;

    void consume(size_t units) {
        if (units > remaining_) throw StorageError{7, "reflection metadata budget"};
        remaining_ -= units;
    }
    const metadata::PeView& pe(const Image& image) {
        if (!pe_) pe_.emplace(image.bytes);
        return *pe_;
    }
    const metadata::Tables& tables(const Image& image) {
        if (!tables_) tables_.emplace(pe(image));
        return *tables_;
    }
    static void local(const Plan& plan, uint32_t token) {
        if (!plan.classes.count(token)) throw StorageError{5, "external or constructed type metadata unavailable"};
    }
    Number version(const Image& image, StringPool& strings, Op op) {
        const auto& view = pe(image);
        metadata::ByteReader bytes(image.bytes);
        if (op == Op::StreamVersion) {
            auto stream = view.stream("#~");
            if (!stream.size) stream = view.stream("#-");
            const metadata::ByteReader data(image.bytes, stream);
            return {Kind::I32, (uint32_t{data.read8(stream.offset + 4)} << 16) |
                               uint32_t{data.read8(stream.offset + 5)}};
        }
        const auto field = view.cli().offset + 8;
        const auto root = view.map_rva(bytes.read32(field), field, "invalid metadata directory");
        const auto size = bytes.read32(root.offset + 12);
        bytes.require(root.offset + 16, size, "invalid metadata version");
        consume(size);
        const auto start = reinterpret_cast<const char*>(image.bytes.data() + root.offset + 16);
        const std::string_view value(start, size);
        return {Kind::String, domain_metadata_string(strings, value.substr(0, value.find('\0')))};
    }

    // The TypeDef namespace comes from the outermost enclosing definition.
    // Do not expose the global <Module> pseudo-type in name-based lookup.
    const Parts& describe(const Plan& plan, StringPool& strings, uint32_t token, unsigned depth = 0) {
        if (const auto it = names_.find(token); it != names_.end()) return it->second;
        local(plan, token);
        if (depth >= 64 || names_.size() >= 65536) throw StorageError{7, "type name nesting or count"};
        const auto& data = tables(*plan.image);
        const auto rid = token & 0xffffffu;
        const auto name = data.string(data.get(2, rid, 1));
        consume(name.size() + 1);
        Parts parts;
        parts.name = domain_metadata_string(strings, name);
        std::u16string full;
        const auto outer = plan.classes.at(token).enclosing;
        if (outer) {
            const auto& parent = describe(plan, strings, outer, depth + 1);
            parts.space = parent.space;
            full = strings.text(parent.full);
            full += u'+';
        } else {
            const auto space = data.string(data.get(2, rid, 2));
            if (!space.empty()) {
                consume(space.size());
                parts.space = domain_metadata_string(strings, space);
                full = strings.text(parts.space);
                full += u'.';
            }
        }
        for (auto ch : strings.text(parts.name)) {
            if (std::u16string_view(u"\\+,&*[]").find(ch) != std::u16string_view::npos) full += u'\\';
            full += ch;
        }
        consume(full.size());
        parts.full = strings.create(full);
        return names_.emplace(token, parts).first->second;
    }

    uint32_t nested(const Plan& plan, StringPool& strings, uint32_t parent, uint32_t id, uint32_t flags) {
        if (!id) throw StorageError{6, "System.ArgumentNullException"};
        const auto& key = strings.text(id);
        uint32_t found = 0;
        for (const auto& item : plan.classes) {
            consume(1);
            if (item.second.enclosing != parent) continue;
            const auto visibility = (item.second.attributes & 7u) == 2 ? 16u : 32u;
            if (!(flags & visibility)) continue;
            if (!matches_name(plan, strings, item.first, key, (flags & 1u) != 0)) continue;
            if (found) throw StorageError{6, "System.Reflection.AmbiguousMatchException"};
            found = item.first;
        }
        return found;
    }

    // Rank zero denotes SZARRAY, rank one denotes [*]. The caller must
    // intern the suffixes from the element outwards in its own loader.
    static bool array_suffixes(std::u16string_view& name, std::vector<uint32_t>& dimensions) {
        const auto start = name.find(u'[');
        if (start == name.npos) return true;
        auto rest = name.substr(start);
        name = name.substr(0, start);
        if (name.empty()) return false;
        if (name.find_first_of(u"\\,&*]") != name.npos || name.find(u'\0') != name.npos)
            throw StorageError{5, "unsupported array element name"};
        const auto take = [&](char16_t ch) {
            if (rest.empty() || rest.front() != ch) return false;
            rest.remove_prefix(1);
            while (!rest.empty() && (rest.front() == u' ' || (rest.front() >= u'\t' && rest.front() <= u'\r')))
                rest.remove_prefix(1);
            return true;
        };
        while (!rest.empty()) {
            if (rest.front() == u'*' || rest.front() == u'&' || rest.front() == u',')
                throw StorageError{5, "unsupported array name modifier"};
            if (!take(u'[') || rest.empty()) return false;
            uint32_t rank = 0;
            if (take(u'*')) {
                rank = 1;
            } else if (take(u',')) {
                rank = 2;
                while (take(u',')) ++rank;
            } else if (rest.front() != u']') {
                // A generic argument list cannot be treated as an array.
                throw StorageError{5, "unsupported bracketed type name"};
            }
            if (!take(u']')) return false;
            if (dimensions.size() >= 64) throw StorageError{7, "type array nesting limit"};
            dimensions.push_back(rank);
        }
        return true;
    }

    uint32_t find(const Plan& plan, StringPool& strings, Op op, uint32_t id, bool fail, bool fold,
                  std::vector<uint32_t>* dimensions) {
        if (!id) throw StorageError{6, "System.ArgumentNullException"};
        std::u16string_view name = strings.text(id);
        consume(name.size());
        bool search_core = op == Op::FindInType;
        if (name.empty() && !search_core) throw StorageError{6, "System.ArgumentException"};
        if (dimensions && !array_suffixes(name, *dimensions)) {
            if (fail) throw StorageError{6, "System.ArgumentException"};
            return 0;
        }
        const auto comma = name.find(u',');
        if (comma != name.npos) {
            if (!search_core) throw StorageError{5, "assembly qualifier not supported here"};
            auto qualifier = name.substr(comma + 1);
            while (!qualifier.empty() && qualifier.front() == u' ') qualifier.remove_prefix(1);
            const auto full = assembly_display_name(*plan.image, strings);
            const auto simple = domain_metadata_string(strings, plan.image->assembly_name);
            if (compare_char_text(qualifier, strings.text(full), true) &&
                compare_char_text(qualifier, strings.text(simple), true))
                throw StorageError{5, "assembly outside current image"};
            name = name.substr(0, comma);
            search_core = false;
        }
        if (name.find_first_of(u"[]*&\\") != name.npos || name.find(u'\0') != name.npos)
            throw StorageError{5, "unsupported type name syntax"};
        for (const auto& item : plan.classes) {
            if (item.first == local_module) continue;
            const auto& full = strings.text(describe(plan, strings, item.first).full);
            consume(full.size() + 1);
            if (!compare_char_text(full, name, fold)) return item.first;
        }
        if (search_core) {
            constexpr struct { std::u16string_view name; Kind kind; } core[] = {
                {u"System.Int32", Kind::I32}, {u"System.Boolean", Kind::Boolean},
                {u"System.String", Kind::String}, {u"System.Object", Kind::Object}, {u"System.Void", Kind::VoidType}
            };
            for (const auto& item : core)
                if (!compare_char_text(item.name, name, fold)) return static_cast<uint32_t>(item.kind);
            if (name.size() >= 7 && !compare_char_text(u"System.", name.substr(0, 7), fold))
                throw StorageError{5, "unprojected core library lookup"};
        }
        if (fail) throw StorageError{6, "System.TypeLoadException"};
        return 0;
    }
};

}  // namespace novaclr::vm::typed::image_query
#endif
