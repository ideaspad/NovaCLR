#include "arg_iterator.h"

#include "argument_frames.h"
#include "service_catalog.h"

#include <algorithm>
#include <initializer_list>
#include <string_view>

namespace novaclr::bcl::net10 {
namespace {

using Id = std::uint32_t;
using types::Definition;
using types::BindingScope;
using ir::Kind;

constexpr Id init = 0x06000251;
constexpr Id next = 0x06000255;
constexpr Id next_type = 0x0600025b;

bool matches(Bytes bytes, std::initializer_list<std::uint8_t> expected) {
    return bytes.size == expected.size() && std::equal(expected.begin(), expected.end(), bytes.data);
}

bool authenticated(const BindingScope& scope, Definition method) {
    return scope.core_library() == method.image && scope.is_framework(method.image);
}

[[noreturn]] void refuse(Definition method) {
    throw Failure{Error::Unsupported, "Unverified ArgIterator projection", unknown_offset,
                  unknown_offset, method.token, 0, method.image};
}

bool wrapper(const BindingScope& scope, Definition method) {
    if (!authenticated(scope, method) ||
        (method.token != init && method.token != next && method.token != next_type)) {
        return false;
    }
    const auto& image = scope.image(method.image);
    const auto info = image.method(method.token);
    if (info.owner != scope.find_type(method.image, "System", "ArgIterator").token ||
        !info.rva || info.impl_flags) {
        return false;
    }
    const auto body = image.body(method.token);
    if (body.has_eh || body.init_locals) {
        return false;
    }
    const auto& tables = image.tables();
    switch (method.token) {
    case init:
        return info.flags == 0x1886 && info.name == ".ctor" &&
               matches(info.signature, {0x20, 1, 1, 0x11, 0x82, 0x98}) &&
               body.local_signature && matches(tables.blob(tables.column(body.local_signature, 0)), {7, 1, 0x18}) &&
               matches(body.il, {0x0f, 1, 0x28, 0xf4, 6, 0, 6, 0x0a, 6, 0x2d, 0x0b,
                                 0x28, 0x47, 0x22, 0, 6, 0x73, 0x87, 0x0c, 0, 6, 0x7a,
                                 2, 0x28, 0x50, 2, 0, 6, 6, 0x28, 0x52, 2, 0, 6, 0x2a});
    case next:
        return info.flags == 0x86 && info.name == "GetNextArg" &&
               matches(info.signature, {0x20, 0, 0x16}) &&
               body.local_signature && matches(tables.blob(tables.column(body.local_signature, 0)), {7, 1, 0x16}) &&
               matches(body.il, {2, 0x7b, 5, 2, 0, 4, 0x2d, 5, 0x28, 0x89, 0x24, 0, 6,
                                 2, 0x7b, 8, 2, 0, 4, 0x2d, 0x0b, 0x28, 0x3f, 0x22, 0, 6,
                                 0x73, 0xc5, 0x18, 0, 6, 0x7a, 0x12, 0, 0xfe, 0x15, 0xcd, 0, 0, 2,
                                 2, 0x28, 0x50, 2, 0, 6, 0x12, 0, 0xe0, 0x28, 0x56, 2, 0, 6, 6, 0x2a});
    default:
        return info.flags == 0x86 && info.name == "GetNextArgType" &&
               matches(info.signature, {0x20, 0, 0x11, 0x82, 0x9c}) && !body.local_signature &&
               matches(body.il, {2, 0x28, 0x50, 2, 0, 6, 0x28, 0x5c, 2, 0, 6, 0x28, 0xf7, 6, 0, 6, 0x2a});
    }
}

bool pointer_source(const metadata::CliImage& image, Id owner) {
    const auto get = image.method(0x06000250);
    if (get.owner != owner || get.name != "get_ThisPtr" || get.flags != 0x881 ||
        get.impl_flags || !get.rva || !matches(get.signature, {0x20, 0, 0x0f, 0x11, 0x81, 0xc8})) {
        return false;
    }
    const auto body = image.body(get.token);
    // The pointer would be exactly the address of the first field. Its
    // single consumer takes the iterator by address, not its scalar cookie.
    return !body.has_eh && !body.local_signature &&
           matches(body.il, {2, 0x7c, 5, 2, 0, 4, 0x28, 0x25, 0, 0, 0x2b, 0x2a});
}

bool handle_consumer(const BindingScope& scope, Id image_index) {
    const auto& image = scope.image(image_index);
    const auto convert = image.method(0x060006f7);
    if (convert.owner != scope.find_type(image_index, "System", "RuntimeTypeHandle").token ||
        convert.name != "FromIntPtr" || convert.flags != 0x96 || convert.impl_flags || !convert.rva ||
        !matches(convert.signature, {0, 1, 0x11, 0x82, 0x9c, 0x18})) {
        return false;
    }
    const auto body = image.body(convert.token);
    return !body.has_eh && !body.local_signature &&
           matches(body.il, {2, 0x28, 0xfb, 6, 0, 6, 0x73, 6, 7, 0, 6, 0x2a});
}

}  // namespace

ArgIteratorFields arg_iterator_fields(types::InstantiationTable& table) {
    const auto owner = table.core_type("ArgIterator");
    const auto def = table.type(owner).definition;
    if (!authenticated(table.scope(), def)) {
        refuse(def);
    }
    const auto& tables = table.scope().image(def.image).tables();
    const auto fields = table.instance_fields(owner);
    const auto field = [&](Id index, Id token, std::string_view name, types::TypeId type) {
        const auto& member = table.field(fields[index]);
        return member.definition == Definition{def.image, token} && member.owner == owner &&
               member.flags == 1 && member.value == type && tables.string(tables.column(token, 1)) == name;
    };
    if (fields.size() != 4 || !field(0, 0x04000205, "_argCookie", table.primitive(0x18)) ||
        !field(1, 0x04000206, "_sigPtr", table.bind_type_in(owner, 0x02000073)) ||
        !field(2, 0x04000207, "_argPtr", table.primitive(0x18)) ||
        !field(3, 0x04000208, "_remainingArgs", table.primitive(8))) {
        refuse(def);
    }
    return {fields[0], fields[3], fields[2]};
}

bool returns_typed_reference(const BindingScope& scope, Definition method) {
    return method.token == next && wrapper(scope, method);
}

bool argument_nonzero(types::InstantiationTable& table, types::MethodId current,
                      const std::vector<ir::Fact>& inputs, ir::ManagedOp op,
                      Id token, Id offset) {
    const auto def = table.method(current).definition;
    const auto& scope = table.scope();
    if (!authenticated(scope, def)) {
        return false;
    }
    const auto& image = scope.image(def.image);
    if (def.token == init && op == ir::ManagedOp::Call && token == 0x060006f4 && offset == 2 &&
        inputs.size() == 2 && inputs[1].kind == ir::FactKind::ActiveArgumentHandle && wrapper(scope, def)) {
        const auto get = image.method(token);
        const auto body = image.body(token);
        return get.owner == scope.find_type(def.image, "System", "RuntimeArgumentHandle").token &&
               get.name == "get_Value" && matches(get.signature, {0x20, 0, 0x18}) && !body.has_eh &&
               matches(body.il, {2, 0x7b, 0xf6, 2, 0, 4, 0x2a});
    }
    if (op != ir::ManagedOp::LoadField || inputs.size() != 1 ||
        (inputs[0].kind != ir::FactKind::ActiveIterator &&
         inputs[0].kind != ir::FactKind::NonEmptyIterator)) {
        return false;
    }
    if (def.token == 0x0600025a) {
        const auto get = image.method(def.token);
        const auto body = image.body(def.token);
        return token == 0x04000205 && offset == 1 &&
               get.owner == scope.find_type(def.image, "System", "ArgIterator").token &&
               get.name == "GetRemainingCount" && matches(get.signature, {0x20, 0, 8}) &&
               !body.has_eh && matches(body.il, {2, 0x7b, 5, 2, 0, 4, 0x2d, 5, 0x28, 0x89, 0x24, 0, 6,
                                                2, 0x7b, 8, 2, 0, 4, 0x2a});
    }
    return def.token == next && wrapper(scope, def) &&
           ((token == 0x04000205 && offset == 1) ||
            (token == 0x04000208 && offset == 0x0e && inputs[0].kind == ir::FactKind::NonEmptyIterator));
}

std::optional<ir::ManagedBinding> ArgIteratorProof::binding(ir::ManagedOp op, Id token, Id offset) const {
    if (code_.empty() || op != ir::ManagedOp::Call || offset != offset_ || token != token_) {
        return std::nullopt;
    }
    return binding_;
}

ArgIteratorProof prove_arg_iterator(types::InstantiationTable& table, types::MethodId method) {
    const auto& caller = table.method(method);
    const auto def = caller.definition;
    const auto& scope = table.scope();
    if (!authenticated(scope, def) || (def.token != init && def.token != next && def.token != next_type)) {
        return {};
    }
    const auto& image = scope.image(def.image);
    if (!wrapper(scope, def) || !pointer_source(image, table.type(caller.owner).definition.token)) {
        refuse(def);
    }
    arg_iterator_fields(table);
    const auto token = def.token + 1;
    const auto target = table.bind_method(method, token);
    const auto& entry = table.method(target);
    const auto operation = classify_service_at(scope, def, entry.definition);
    const auto expected = def.token == init ? Service::ArgIteratorInit :
                          def.token == next ? Service::ArgIteratorNext : Service::ArgIteratorNextType;
    if (entry.definition != Definition{def.image, token} || entry.owner != caller.owner || operation != expected) {
        refuse(def);
    }
    ArgIteratorProof proof;
    proof.token_ = token;
    const auto body = image.body(def.token);
    auto& code = proof.code_;
    code.assign(body.il.data, body.il.data + body.il.size);
    auto& binding = proof.binding_;
    binding.symbol = target;
    binding.service = static_cast<Id>(operation);
    binding.argument_frame = true;
    binding.parameters.push_back({Kind::ByRef, caller.owner});
    // Preserve all original IL offsets and managed checks. The only
    // non-managed representations are removed inside the proven chain.
    const Id get = def.token == init ? 0x17 : def.token == next ? 0x29 : 1;
    std::fill_n(code.begin() + get, 5, std::uint8_t{0});
    if (def.token == init) {
        proof.offset_ = 0x1d;
        binding.parameters.push_back({Kind::NativeInt, table.primitive(0x18)});
    } else if (def.token == next) {
        proof.offset_ = 0x31;
        code[0x30] = 0; // Keep ldloca as a managed borrow through the service.
        binding.parameters.push_back({Kind::ByRef, table.primitive(0x16)});
        binding.writes_last_argument = true;
    } else {
        if (!handle_consumer(scope, def.image)) {
            refuse(def);
        }
        proof.offset_ = 6;
        // The QCall result flows directly to FromIntPtr and then ret. Keep
        // the verified type handle instead of constructing a host pointer.
        std::fill_n(code.begin() + 0x0b, 5, std::uint8_t{0});
        binding.value = {Kind::Value, table.core_type("RuntimeTypeHandle")};
    }
    return proof;
}

bool valid_arg_iterator_site(const types::InstantiationTable& table, types::MethodId caller,
                             const ir::ManagedSite& site) {
    if (!site.binding.symbol || site.op != ir::ManagedOp::Call) {
        return false;
    }
    const auto& source = table.method(caller);
    const auto def = source.definition;
    const auto& target = table.method(site.binding.symbol);
    const auto& scope = table.scope();
    if (!wrapper(scope, def) || target.owner != source.owner ||
        target.definition != Definition{def.image, def.token + 1}) {
        return false;
    }
    const bool peek = def.token == next_type;
    const auto offset = def.token == init ? 0x1du : def.token == next ? 0x31u : 6u;
    if (site.il_offset != offset || site.count != (peek ? 1u : 2u) ||
        site.binding.parameters.size() != site.count) {
        return false;
    }
    ir::ManagedBinding expected;
    expected.symbol = site.binding.symbol;
    expected.service = static_cast<Id>(classify_service_at(scope, def, target.definition));
    expected.argument_frame = true;
    expected.parameters.push_back({Kind::ByRef, source.owner});
    if (peek) {
        expected.value = {Kind::Value, source.result};
    } else if (def.token == init) {
        expected.parameters.push_back({Kind::NativeInt, target.parameters.at(1)});
    } else {
        expected.parameters.push_back({Kind::ByRef, source.result});
        expected.writes_last_argument = true;
    }
    return expected.value == site.result && expected == site.binding;
}

}  // namespace novaclr::bcl::net10
