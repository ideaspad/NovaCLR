#include "vm/typed/plan.h"
#include "vm/typed/delegate_bind.h"

#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {

using namespace novaclr::vm::typed;
using novaclr::metadata::parse_image;
using novaclr::metadata::ParseError;

void check(bool pass) {
    if (!pass) throw std::runtime_error("signature expectation failed");
}

template<class Operation>
void rejects(int32_t status, Operation op) {
    try {
        op();
    } catch (const ParseError& error) {
        if (error.status == status) return;
        throw;
    }
    throw std::runtime_error("expected rejection");
}

void verify(const Image& image) {
    const Module m(image);
    const auto& tables = m.tables;
    const Type i32{Kind::I32}, ro{Kind::ReadOnlySpan}, ref{Kind::ByRef};
    const Type object{Kind::Object}, function{Kind::Function};
    uint32_t entries = 0, locals = 0, methods = 0, constructors = 0, invokes = 0;
    uint32_t begins = 0, ends = 0;
    for (const auto& method : image.methods) {
        if (method.name == "BeginInvoke" || method.name == "EndInvoke") {
            const auto sig = m.signature(method.token);
            check(m.classes.at(m.owners.at(method.token)).delegate && sig.instance);
            auto args = std::vector<Type>(4, ref);
            if (method.name == "BeginInvoke") {
                args.push_back(apm_callback);
                args.push_back(object);
                check(sig.result == apm_result);
                ++begins;
            } else {
                args.push_back(apm_result);
                check(sig.result == Type{Kind::Void});
                ++ends;
            }
            check(sig.parameters == args);
            rejects(3, [&] {
                auto bytes = image.bytes;
                check(method.signature_size > 2);
                bytes[method.signature_offset + 2] = 0xff;
                const auto changed = parse_image(bytes.data(), bytes.size());
                Module(changed).signature(method.token);
            });
            continue;
        }
        ++methods;
        const auto sig = m.signature(method.token);
        const auto slots = m.locals(method);
        check(slots.size() == method.local_count);
        check(sig.parameters.size() == method.parameter_count);
        check(sig.instance == ((method.flags & 0x10u) == 0));
        if (!slots.empty()) ++locals;
        if (method.type == "Language14" && (method.flags & 7u) == 6u && !sig.instance) {
            check(sig.result == i32 && sig.parameters.empty());
            ++entries;
        }
        if (m.classes.at(m.owners.at(method.token)).delegate) {
            if (method.name == ".ctor") {
                check(sig.parameters == std::vector<Type>{object, function});
                ++constructors;
            } else if (method.name == "Invoke") {
                check(sig.parameters == std::vector<Type>(4, ref));
                ++invokes;
            }
        }
    }
    check(begins == 1 && ends == 1);
    check(entries == 17 && constructors == 1 && invokes == 1 && locals > 0);
    uint32_t specs = 0, spans = 0, methodspecs = 0, managed = 0, builtins = 0;
    for (uint32_t row = 1; row <= tables.count(27); ++row) {
        const Type value = m.type(0x1b000000u | row);
        ++specs;
        if (value == ro || value.kind == Kind::Span) ++spans;
        else check(value == i32);
    }
    check(spans == 3 && specs == 4);
    uint32_t items = 0, actions = 0;
    for (uint32_t row = 1; row <= tables.count(10); ++row) {
        const auto name = tables.string(tables.get(10, row, 1));
        const uint32_t parent = tables.get(10, row, 0);
        const uint32_t token = 0x0a000000u | row;
        if (name == "get_Item") {
            const auto sig = m.signature(token);
            check(sig.instance && sig.result == ref && sig.parameters == std::vector<Type>{i32});
            ++items;
        } else if ((parent & 7) == 1 && tables.string(tables.get(1, parent >> 3, 1)) == "Action" &&
                   name == ".ctor") {
            check(m.signature(token).parameters == std::vector<Type>{object, function});
            ++actions;
        }
    }
    check(items == 3 && actions == 1);
    for (uint32_t row = 1; row <= tables.count(43); ++row) {
        const uint32_t token = 0x2b000000u | row;
        const auto sig = m.signature(token);
        if (sig.result == i32 && sig.parameters == std::vector<Type>{ro}) ++managed;
        else if (sig.result == ro && sig.parameters == std::vector<Type>{{Kind::FieldHandle}}) ++builtins;
        ++methodspecs;
        const auto blob = tables.blob(tables.get(43, row, 1));
        check(blob.size == 3 && image.bytes[blob.offset + 2] == 8);
        const auto reject_argument = [&](uint8_t tag, int32_t status) {
            auto bytes = image.bytes;
            bytes[blob.offset + 2] = tag;
            const auto changed = parse_image(bytes.data(), bytes.size());
            rejects(status, [&] { Module(changed).signature(token); });
        };
        reject_argument(0x0e, 5); // string is a legal argument, outside the I4 specialization.
        reject_argument(0xff, 3);
    }
    check(managed == 1 && builtins == 1 && methodspecs == 2);
    uint32_t fields = 0, delegates = 0;
    for (uint32_t row = 1; row <= tables.count(4); ++row) {
        const uint32_t token = 0x04000000u | row;
        if (tables.get(4, row, 0) & 0x100) {
            rejects(5, [&] { m.field(token); });
            continue;
        }
        const auto value = m.field(token);
        check(value.owner == m.owners.at(token));
        ++fields;
        if (value.type.kind == Kind::Delegate) {
            check(value.type.token >> 24 == (value.is_static ? 2u : 1u));
            ++delegates;
        }
    }
    check(delegates == 2);
    // An auto-layout class can store a native integer in an instance slot.
    // Keep the signedness tag even when both project to the same stack kind.
    constexpr uint32_t field_token = 0x04000001;
    const auto original = m.field(field_token);
    const auto field_blob = tables.blob(tables.get(4, 1, 2));
    check(field_blob.size == 2 && image.bytes.at(field_blob.offset + 1) == 0x08 &&
          !original.is_static && original.type == i32 && m.classes.at(original.owner).instance_supported);
    for (uint8_t tag : {uint8_t{0xff}, uint8_t{0x18}, uint8_t{0x19}}) {
        auto bytes = image.bytes;
        bytes[field_blob.offset + 1] = tag;
        const auto changed = parse_image(bytes.data(), bytes.size());
        if (tag == 0xff) {
            rejects(3, [&] { Module(changed).field(field_token); });
            continue;
        }
        const auto instance = Module(changed).field(field_token);
        check(!instance.is_static && instance.owner == original.owner && instance.storage_element == tag &&
              instance.type == Type{sizeof(void*) == 4 ? Kind::I32 : Kind::I64});
        // Only change FieldAttributes.Static. Static native integers remain
        // outside this projection, even for a supported declaring class.
        bytes.at(tables.offset(4, 1, 0)) |= 0x10;
        const auto as_static = parse_image(bytes.data(), bytes.size());
        rejects(5, [&] { Module(as_static).field(field_token); });
    }
    rejects(3, [&] { m.signature(0x06000000); });
    rejects(3, [&] { m.field(0x04000000); });
    rejects(3, [&] { m.type(0x01000000); });
    std::cout << "entries=" << entries << " methods=" << methods << " local_lists=" << locals
              << " fields=" << fields << " typespec=" << specs << " methodspec=" << methodspecs << '\n';
}

}  // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    std::ifstream input(argv[1], std::ios::binary);
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{input}, {});
    verify(parse_image(bytes.data(), bytes.size()));
    return 0;
} catch (const ParseError& error) {
    std::cerr << error.status << " at " << error.offset << " " << error.reason << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
