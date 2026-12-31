#include "resource_reader.h"

#include <algorithm>
#include <initializer_list>

namespace novaclr::bcl::net10 {
namespace {

using types::InstantiationTable;
using types::MethodId;
using U32 = std::uint32_t;
constexpr U32 hash_token = 0x06002ca3;
constexpr U32 position_token = 0x06002ca4;
constexpr U32 read_token = 0x06002ca1;

bool exact(Bytes value, std::initializer_list<std::uint8_t> expected) {
    return value.size == expected.size() && std::equal(expected.begin(), expected.end(), value.data);
}

bool reader(InstantiationTable& table, MethodId method) {
    const auto& instance = table.method(method);
    const auto image = instance.definition.image;
    const auto& scope = table.scope();
    return image == scope.core_library() && scope.is_framework(image) && instance.arguments.empty() &&
           table.type(instance.owner).arguments.empty() &&
           table.type(instance.owner).definition == scope.find_type(image, "System.Resources", "ResourceReader");
}

bool read_site(InstantiationTable& table, MethodId method) {
    const auto& source = table.method(method);
    if (source.definition.token != read_token || !reader(table, method)) {
        return false;
    }
    const auto& image = table.scope().image(source.definition.image);
    const auto info = image.method(read_token);
    const auto body = image.body(read_token);
    // The only use is new ReadOnlySpan<byte>(p, 4) followed immediately
    // by the original call to BinaryPrimitives.ReadInt32LittleEndian.
    return info.name == "ReadUnalignedI4" && info.flags == 0x91 && !info.impl_flags &&
           exact(info.signature, {0, 1, 8, 0x0f, 8}) && !body.has_eh && !body.local_signature &&
           exact(body.il, {2, 0x1a, 0x73, 0x56, 0, 0, 0x0a, 0x28, 0x85, 0x3d, 0, 6, 0x2a});
}

}  // namespace

bool ResourceIndex::load(types::FieldId field, U32 offset) const noexcept {
    return field == field_ && offset == load_offset_;
}

bool ResourceIndex::read(MethodId target, U32 offset) const noexcept {
    return target == read_ && offset == load_offset_ + 11;
}

std::optional<ResourceIndex> ResourceIndex::prove(InstantiationTable& table, MethodId caller) {
    const auto& method = table.method(caller);
    const auto def = method.definition;
    const bool hash = def.token == hash_token;
    if ((!hash && def.token != position_token) || !reader(table, caller)) {
        return std::nullopt;
    }
    const auto& image = table.scope().image(def.image);
    const auto info = image.method(def.token);
    const auto body = image.body(def.token);
    if (info.flags != 0x81 || info.impl_flags || !exact(info.signature, {0x20, 1, 8, 8}) || body.has_eh ||
        info.name != (hash ? "GetNameHash" : "GetNamePosition")) {
        return std::nullopt;
    }
    // Preserve the managed array branch, the signed index conversion, the
    // index * 4 arithmetic, and all position validation and exception edges.
    const auto& rows = image.tables();
    if (hash ? body.local_signature || !exact(body.il, {
        0x02, 0x7b, 0x3e, 0x08, 0x00, 0x04, 0x2d, 0x09, 0x02, 0x7b, 0x37, 0x08,
        0x00, 0x04, 0x03, 0x94, 0x2a, 0x02, 0x7b, 0x38, 0x08, 0x00, 0x04, 0x03,
        0xd3, 0x1a, 0x5a, 0x58, 0xe0, 0x28, 0xa1, 0x2c, 0x00, 0x06, 0x2a
    }) : !body.local_signature || !exact(rows.blob(rows.column(body.local_signature, 0)), {7, 1, 8}) ||
         !exact(body.il, {
        0x02, 0x7b, 0x3e, 0x08, 0x00, 0x04, 0x2d, 0x0b, 0x02, 0x7b, 0x39, 0x08,
        0x00, 0x04, 0x03, 0x94, 0x0a, 0x2b, 0x12, 0x02, 0x7b, 0x3a, 0x08, 0x00,
        0x04, 0x03, 0xd3, 0x1a, 0x5a, 0x58, 0xe0, 0x28, 0xa1, 0x2c, 0x00, 0x06,
        0x0a, 0x06, 0x16, 0x32, 0x11, 0x06, 0x6a, 0x02, 0x7b, 0x36, 0x08, 0x00,
        0x04, 0x02, 0x7b, 0x35, 0x08, 0x00, 0x04, 0x59, 0x31, 0x16, 0x28, 0x97,
        0x21, 0x00, 0x06, 0x06, 0x8c, 0x6e, 0x01, 0x00, 0x02, 0x28, 0x57, 0x1f,
        0x00, 0x06, 0x73, 0x10, 0x13, 0x00, 0x06, 0x7a, 0x06, 0x2a
    })) {
        return std::nullopt;
    }
    ResourceIndex proof;
    proof.field_ = table.bind_field(caller, hash ? 0x04000838 : 0x0400083a);
    proof.read_ = table.bind_method(caller, read_token);
    const auto& field = table.field(proof.field_);
    const auto& pointer = table.type(field.value);
    const auto& read = table.method(proof.read_);
    if (field.flags != 1 || field.owner != method.owner || pointer.element != 0x0f ||
        pointer.arguments.size() != 1 || pointer.arguments.front() != table.primitive(8) ||
        read.parameters.size() != 1 || read.parameters.front() != field.value ||
        read.owner != method.owner || !read_site(table, proof.read_)) {
        return std::nullopt;
    }
    proof.load_offset_ = hash ? 0x12 : 0x14;
    proof.code_.assign(body.il.data, body.il.data + body.il.size);
    // conv.u is a representation-only identity in this sealed pointer
    // chain. An original offset and a charged nop remain at the same site.
    proof.code_[proof.load_offset_ + 10] = 0;
    return proof;
}

bool resource_reader_field(InstantiationTable& table, MethodId caller, types::FieldId field, U32 offset) {
    const auto proof = ResourceIndex::prove(table, caller);
    return proof && proof->load(field, offset);
}

bool resource_reader_call(InstantiationTable& table, MethodId caller, MethodId target, U32 offset) {
    const auto proof = ResourceIndex::prove(table, caller);
    return proof && proof->read(target, offset);
}

bool resource_span_call(InstantiationTable& table, MethodId caller, MethodId target, U32 offset) {
    if (offset != 2 || !read_site(table, caller) || table.bind_method(caller, 0x0a000056) != target) {
        return false;
    }
    const auto def = table.method(caller).definition;
    const auto& ctor = table.method(target);
    const auto& span = table.type(ctor.owner);
    const auto& scope = table.scope();
    const auto& image = scope.image(def.image);
    if (ctor.definition != types::Definition{def.image, 0x06001cd6} ||
        span.definition != scope.find_type(def.image, "System", "ReadOnlySpan`1") ||
        span.arguments.size() != 1 || span.arguments.front() != table.primitive(5)) {
        return false;
    }
    const auto info = image.method(ctor.definition.token);
    const auto body = image.body(ctor.definition.token);
    // Original GC-shape guard and argument validation precede both stores.
    if (info.name != ".ctor" || info.flags != 0x1886 || info.impl_flags != 0x100 ||
        !exact(info.signature, {0x20, 2, 1, 0x0f, 1, 8}) || body.has_eh || body.local_signature ||
        !exact(body.il, {
            0x28, 0xb4, 0x04, 0x00, 0x2b, 0x2c, 0x0f, 0xd0, 0x04, 0x00, 0x00, 0x1b,
            0x28, 0x81, 0x0a, 0x00, 0x06, 0x28, 0x48, 0x24, 0x00, 0x06, 0x04, 0x16,
            0x2f, 0x05, 0x28, 0x4a, 0x24, 0x00, 0x06, 0x02, 0x03, 0x7d, 0x1d, 0x08,
            0x00, 0x0a, 0x02, 0x04, 0x7d, 0x1e, 0x08, 0x00, 0x0a, 0x2a
        })) {
        return false;
    }
    const auto& data = table.field(table.bind_field(target, 0x0a00081d));
    const auto& length = table.field(table.bind_field(target, 0x0a00081e));
    return data.owner == ctor.owner && data.value == table.byref(table.primitive(5)) &&
           length.owner == ctor.owner && length.value == table.primitive(8);
}

}  // namespace novaclr::bcl::net10
