#include "vm/typed/linked_span.h"
#include "vm/typed/linked_bytes.h"
#include "vm/typed/indirect.h"
#include "metadata/type_spec.h"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace novaclr::vm::typed;
namespace md = novaclr::metadata;

namespace {
unsigned checks = 0;
void expect(bool ok, const char* label) {
    ++checks;
    if (!ok) throw std::runtime_error(label);
}

const Method& find(const Image& image, const std::string& type, const std::string& name) {
    const auto item = std::find_if(image.methods.begin(), image.methods.end(),
                                   [&](const Method& m) { return m.type == type && m.name == name; });
    expect(item != image.methods.end(), "missing method");
    return *item;
}

void setup(const Module& mod, const Method& method, LinkedFunction& body, Type receiver) {
    body.module = &mod;
    body.scope.image = body.function.origin = &mod.image;
    body.scope.entry = method.token;
    body.function.method = &method;
    body.function.owner = mod.owners.at(method.token);
    body.receiver = receiver;
    expect(linked_span_signature(mod, method, body.slots), method.name.c_str());
    body.function.signature = body.slots.signature;
    decode(mod, body.function);
}

void test_service(const Module& mod, LinkedFunction& caller, LinkedFunction& other, bool create) {
    unsigned services = 0;
    for (const auto& ins : caller.function.code) {
        if (ins.op != 0x28 || (ins.operand >> 24) != 43) continue;
        const auto spec = md::read_method_spec(mod.pe, mod.tables, ins.operand, {1, 0});
        const Method& method = mod.image.methods.at((spec.method_token & 0xffffffu) - 1);
        auto b = mod.image.bytes.data() + spec.origin.signature.offset;
        std::vector<uint8_t> args(b, b + spec.origin.signature.size);
        LinkedEdge edge;
        edge.text = u"dirty";
        edge.data = {1, 2};
        edge.target = &caller;
        expect(linked_span_service(caller, method, args, edge), "service not resolved");
        expect(edge.service == &method && edge.target == nullptr && edge.text.empty() && edge.data.empty(),
               "service identity");
        expect(edge.kind == (create ? LinkedKind::CreateSpan : LinkedKind::AddOffset), "service kind");
        expect(!edge.signature.instance, "static service");
        if (create) {
            expect(indirect::equal(edge.signature, {{Kind::LinkedU32Span}, {{Kind::FieldHandle}}, false}),
                   "create shape");
        } else {
            expect(indirect::equal(edge.signature, {{Kind::LinkedU32Reference},
                                                    {{Kind::LinkedU32Reference},
                                                     {sizeof(void*) == 4 ? Kind::I32 : Kind::I64}},
                                                    false}),
                   "add shape");
        }
        auto copy = method;
        expect(!linked_span_service(caller, copy, args, edge), "accepted method copy");
        auto changed = args;
        changed[2] = create ? 8 : 0x1e;
        expect(!linked_span_service(caller, method, changed, edge), "accepted wrong argument");
        changed = args;
        changed.push_back(0);
        expect(!linked_span_service(caller, method, changed, edge), "accepted trailing bytes");
        const auto old = caller.receiver;
        caller.receiver = {Kind::Object};
        expect(!linked_span_service(caller, method, args, edge), "accepted forged receiver");
        caller.receiver = old;
        const auto alternate = other.receiver;
        other.receiver = old;
        expect(!linked_span_service(other, method, args, edge), "accepted forged caller shape");
        other.receiver = alternate;
        const auto entry = caller.scope.entry;
        caller.scope.entry = other.scope.entry;
        expect(!linked_span_service(caller, method, args, edge), "accepted wrong scope");
        caller.scope.entry = entry;
        expect(edge.service == &method, "changed rejected edge");
        auto bad = caller.function.signature.result;
        caller.function.signature.result = {Kind::String};
        expect(!linked_span_service(caller, method, args, edge), "accepted bad caller");
        caller.function.signature.result = bad;
        std::cout << "PASS service " << method.type << "::" << method.name << std::endl;
        ++services;
    }
    expect(services == 1, "service count");
}

void test_element(Image& image, const Module& mod, uint32_t owner, bool writable, bool bytes) {
    const auto* ctor = linked_span_definition(mod, owner, ".ctor", 0, 1);
    expect(ctor && ctor->flags == 0x1886, "missing public element constructor");
    const Kind kind = bytes ? (writable ? Kind::ByteSpan : Kind::ReadOnlyByteSpan)
                            : (writable ? Kind::Span : Kind::ReadOnlySpan);
    const auto reference = Type{bytes ? Kind::ByteAddress : Kind::ByRef};
    LinkedSpanBorrow view{{kind}, writable ? Type{} : reference, static_cast<uint8_t>(bytes ? 5 : 8)};
    LinkedFunction body;
    setup(mod, *ctor, body, {Kind::LinkedU32SpanAddress});
    body.borrow = &view;
    body.arguments.declaring = {view.tag};
    expect(body.borrowed_element_ctor() && valid_span_ctor(body) && !body.borrowed_span_receiver(),
           "element constructor projection");
    expect(view.element_address() == reference, "wrong element projection");
    unsigned stores = 0, services = 0;
    for (const auto& ins : body.function.code) {
        LinkedEdge edge;
        if (ins.op == 0x7d) {
            expect(linked_span_field(body, ins, edge) && edge.kind == LinkedKind::StoreField, "element store");
            expect(edge.field == (stores ? LinkedField::SpanLength : LinkedField::SpanReference),
                   "wrong element field order");
            ++stores;
        } else if (ins.op == 0x28) {
            const auto spec = md::read_method_spec(mod.pe, mod.tables, ins.operand, {1, 0});
            const auto& method = image.methods.at((spec.method_token & 0xffffffu) - 1);
            const auto* start = image.bytes.data() + spec.origin.signature.offset;
            std::vector<uint8_t> args(start, start + spec.origin.signature.size);
            expect(!stores && !writable && linked_span_service(body, method, args, edge), "AsRef service");
            expect(edge.kind == LinkedKind::AsElementReference && edge.service == &method &&
                       !edge.target && valid_linked_internal_call(body, ins, edge),
                   "AsRef identity");
            LinkedEdge bad;
            auto copy = method;
            expect(!linked_span_service(body, copy, args, bad), "AsRef method copy");
            auto& parameter = image.bytes.at(method.signature_offset + 6);
            const auto saved = parameter;
            parameter = 0x0f;
            expect(!linked_span_service(body, method, args, bad), "AsRef pointer parameter");
            parameter = saved;
            args.at(2) = 0x1e;
            expect(!linked_span_service(body, method, args, bad), "AsRef method variable");
            ++services;
        } else continue;
        body.edges.emplace(ins.il, std::move(edge));
    }
    expect(stores == 2 && services == (writable ? 0u : 1u), "incomplete constructor body");
    verify_linked(body);
    auto& tag = image.bytes.at(ctor->signature_offset + 4);
    const auto saved = tag;
    tag = 0x1e;
    expect(!valid_span_ctor(body) && !linked_span_definition(mod, owner, ".ctor", 0, 1),
           "accepted method variable in element constructor");
    tag = saved;
    const auto expected = view.tag;
    body.arguments.declaring[0] = view.tag = 9;
    expect(!valid_span_ctor(body), "unsupported element tag");
    body.arguments.declaring[0] = view.tag = expected;
    // A verified caller cannot substitute another store or a static-table
    // service in the sealed frame, even with an otherwise identical signature.
    auto& first = body.edges.begin()->second;
    const auto saved_edge = first;
    if (writable) first.field = LinkedField::SpanLength;
    else first.kind = LinkedKind::AddOffset;
    bool rejected = false;
    try {
        verify_linked(body);
    } catch (const novaclr::ir::Error& e) {
        rejected = e.status == 3 && e.image == &image;
    }
    expect(rejected, "accepted substituted element constructor edge");
    first = saved_edge;
    verify_linked(body);
}

void test_views(Image& image, const Module& mod, bool writable) {
    const auto* type = writable ? "System.Span`1" : "System.ReadOnlySpan`1";
    const auto owner = mod.owners.at(find(image, type, "get_Length").token);
    test_element(image, mod, owner, writable, false);
    test_element(image, mod, owner, writable, true);
    const LinkedSpanBorrow view{{writable ? Kind::Span : Kind::ReadOnlySpan}, {Kind::ByRef}, 8};
    const auto attach = [&](LinkedFunction& body, const Method& method) {
        setup(mod, method, body, {Kind::LinkedU32SpanAddress});
        body.borrow = &view;
        body.arguments.declaring = {view.tag};
    };
    if (writable) {
        const auto& method = find(image, type, "get_Item");
        expect(linked_span_definition(mod, owner, "get_Item", 0, 1) == &method, "missing writable Item");
        expect(!linked_span_definition(mod, owner, "get_Item", owner, 1), "accepted readonly modifier");
        expect(!linked_span_definition(mod, owner, "get_Item", 0, 0), "accepted parameterless Item");
        LinkedFunction item;
        attach(item, method);
        expect(item.borrowed_span_item(), "missing closed Item");
        auto no_address = view;
        no_address.reference = {};
        item.borrow = &no_address;
        expect(!item.borrowed_span_item(), "missing reference descriptor");
        item.borrow = &view;
        item.slots.parameters.front() = 9;
        expect(!item.borrowed_span_item(), "accepted unsigned index");
        item.slots.parameters.front() = 8;
        auto& byref = image.bytes.at(method.signature_offset + 2);
        const auto keep = byref;
        byref = 0x1f;
        expect(!linked_span_definition(mod, owner, "get_Item", 0, 1), "accepted modified return");
        byref = keep;
        auto& variable = image.bytes.at(method.signature_offset + 3);
        const auto var = variable;
        variable = 0x1e;
        expect(!linked_span_definition(mod, owner, "get_Item", 0, 1), "accepted method variable");
        variable = var;
        expect(linked_span_definition(mod, owner, "get_Item", 0, 1) == &method, "writable Item restoration");
    }
    for (const auto* name : {"get_Length", "get_IsEmpty"}) {
        const auto& method = find(image, type, name);
        expect(linked_span_definition(mod, owner, name, 0, 0) == &method, "missing property");
        expect(!linked_span_definition(mod, owner, name, 0, 1), "accepted getter arguments");
        LinkedFunction body;
        attach(body, method);
        const bool length = method.name == "get_Length";
        expect(body.borrowed_span_receiver() && body.slots.result == (length ? 8 : 2), "getter type");
        unsigned reads = 0;
        for (auto ins : body.function.code) {
            if (ins.op != 0x7b) continue;
            LinkedEdge edge;
            expect(linked_span_field(body, ins, edge) && edge.field == LinkedField::SpanLength, "length load");
            ins.op = 0x7d;
            expect(!linked_span_field(body, ins, edge), "mutable getter");
            ++reads;
        }
        expect(reads == 1, "wrong length load count");
        auto& result = image.bytes.at(method.signature_offset + 2);
        const auto keep = result;
        result = length ? 2 : 8;
        expect(!linked_span_definition(mod, owner, name, 0, 0), "swapped getter results");
        result = keep;
    }
    const auto* ctor = linked_span_definition(mod, owner, ".ctor", 0, 2);
    expect(ctor != nullptr, "missing span constructor");
    LinkedFunction child;
    attach(child, *ctor);
    expect(valid_span_ctor(child), "constructor shape");
    child.arguments.declaring.front() = 9;
    expect(!valid_span_ctor(child), "mismatched element");
    child.arguments.declaring.front() = view.tag;
    unsigned fields = 0;
    for (auto ins : child.function.code) {
        if (ins.op != 0x7d) continue;
        LinkedEdge edge;
        expect(linked_span_field(child, ins, edge) && edge.kind == LinkedKind::StoreField, "constructor store");
        const bool length = edge.field == LinkedField::SpanLength;
        expect(length || edge.field == LinkedField::SpanReference, "unexpected stored field");
        fields |= length ? 1u : 2u;
        ins.op = 0x7b;
        expect(!linked_span_field(child, ins, edge), "constructor read uninitialized field");
    }
    expect(fields == 3, "missing constructor field");
    for (uint8_t count = 1; count <= 2; ++count) {
        const auto* method = linked_span_definition(mod, owner, "Slice", 0, count);
        expect(method != nullptr, "missing Slice");
        LinkedFunction body;
        attach(body, *method);
        expect(body.borrowed_span_receiver() && body.borrowed_span_slice(), "Slice frame type");
        unsigned calls = 0;
        for (const auto& ins : body.function.code) {
            if (ins.op != 0x73) continue;
            expect(linked_span_ctor(body, ins.operand) == ctor, "constructor token");
            expect(!linked_span_ctor(body, ctor->token), "unbound constructor MethodDef");
            expect(!linked_span_ctor(child, ins.operand), "constructor recursion");
            auto& tag = image.bytes.at(ctor->signature_offset + 4);
            const auto keep = tag;
            tag = 0x1e;
            expect(!linked_span_ctor(body, ins.operand), "constructor takes !!0 instead of !0");
            tag = keep;
            expect(linked_span_ctor(body, ins.operand) == ctor, "constructor signature restoration");
            ++calls;
        }
        expect(calls == 1, "wrong constructor count");
    }
    std::cout << "PASS " << type << " properties, Slice and byref constructor" << std::endl;
}

void test_round_table(Image& image, const Module& mod, const Method& item, bool single) {
    const auto* math = single ? "System.MathF" : "System.Math";
    const auto* name = single ? "get_RoundPower10Single" : "get_RoundPower10Double";
    const uint8_t tag = single ? 12 : 13;
    const uint8_t other = single ? 13 : 12;
    LinkedFunction origin;
    setup(mod, find(image, math, name), origin, {});
    expect(origin.function.signature.result == Type{Kind::LinkedU32Span, tag}, "floating table tag");
    unsigned creates = 0;
    for (const auto& ins : origin.function.code) {
        if (ins.op != 0x28) continue;
        const auto spec = md::read_method_spec(mod.pe, mod.tables, ins.operand, {1, 0});
        const auto& create = image.methods.at((spec.method_token & 0xffffffu) - 1);
        LinkedEdge edge;
        expect(linked_span_service(origin, create, {0x0a, 1, tag}, edge) &&
                   edge.kind == LinkedKind::CreateSpan && valid_linked_internal_call(origin, ins, edge),
               "floating create identity");
        expect(!linked_span_service(origin, create, {0x0a, 1, other}, edge) &&
                   !linked_span_service(origin, create, {0x0a, 1, 9}, edge),
               "floating table element substitution");
        edge.signature.parameters.at(0).token = other;
        expect(!valid_linked_internal_call(origin, ins, edge), "wrong floating handle width");
        ++creates;
    }
    expect(creates == 1, "missing table creation");

    const auto found = std::find_if(image.methods.begin(), image.methods.end(), [&](const Method& m) {
        return m.type == math && m.name == "Round" && m.parameter_count == 3 &&
               m.signature_size > 3 && image.bytes.at(m.signature_offset + 2) == tag;
    });
    expect(found != image.methods.end(), "missing scaled Round");
    std::vector<Type> locals;
    expect(linked_span_locals(mod, *found, locals) && linked_table_element(locals) == tag,
           "floating Round locals");
    LinkedFunction projected;
    projected.module = &mod;
    projected.scope.image = projected.function.origin = &image;
    projected.scope.entry = found->token;
    projected.function.method = &*found;
    projected.function.owner = mod.owners.at(found->token);
    const Type value{single ? Kind::F32 : Kind::F64};
    projected.slots = {{value, {value, {Kind::I32}, {Kind::I32}}, false}, tag, {tag, 8, 0x11}};
    projected.function.signature = projected.slots.signature;
    projected.function.locals = locals;
    expect(valid_linked_internal(projected), "invalid mode frame");
    // Swap the TypeDef for another public Int32 enum of the same compressed
    // length. The CLI stack shape is unchanged, but this is a different API.
    auto& msb = image.bytes.at(found->signature_offset + 6);
    auto& lsb = image.bytes.at(found->signature_offset + 7);
    expect(found->signature_size == 8 && (msb & 0xc0u) == 0x80, "mode token encoding");
    const auto old_msb = msb;
    const auto old_lsb = lsb;
    bool changed = false;
    for (uint32_t i = 32; i <= mod.tables.count(2) && i < 4096; ++i) {
        if (mod.tables.string(mod.tables.get(2, i, 1)) == "MidpointRounding" ||
            linked_enum_tag(mod, 0x02000000u | i) != 8) continue;
        msb = static_cast<uint8_t>(0x80u | (i >> 6));
        lsb = static_cast<uint8_t>(i << 2);
        expect(!valid_linked_internal(projected), "different Int32 enum accepted");
        changed = true;
        break;
    }
    msb = old_msb;
    lsb = old_lsb;
    expect(changed && valid_linked_internal(projected), "mode token restoration");
    locals.front() = {single ? Kind::F64 : Kind::F32};
    expect(!linked_table_element(locals), "inconsistent scale temporary");
    const auto* start = image.bytes.data() + found->signature_offset;
    std::vector<uint8_t> signature(start, start + found->signature_size);
    const auto token = linked_round_parameter(math, "Round", signature);
    expect(token >> 24 == 2 && linked_enum_tag(mod, token) == 8, "missing mode definition");
    signature.at(4) = 9;
    expect(!linked_round_parameter(math, "Round", signature), "accepted unsigned digits");
    signature[4] = 8;
    signature.push_back(0);
    expect(!linked_round_parameter(math, "Round", signature), "accepted trailing parameter data");

    Function body;
    body.method = &*found;
    decode(mod, body);
    unsigned items = 0;
    for (const auto& ins : body.code) {
        if (ins.op != 0x28 || ins.operand >> 24 != 10) continue;
        expect(linked_span_method(mod, ins.operand, tag) == &item, "missing floating get_Item");
        expect(!linked_span_method(mod, ins.operand, other) && !linked_span_method(mod, ins.operand),
               "wrong get_Item instantiation");
        ++items;
    }
    expect(items == 1, "missing floating element access");
    LinkedEdge field;
    field.kind = LinkedKind::FieldToken;
    field.signature.result = {Kind::FieldHandle, tag};
    field.data = {1, 2, 3, 4};
    expect(linked_table_count(field) == (single ? 4u : 2u), "floating field element count");
    field.data.pop_back();
    expect(linked_table_count(field) == (single ? 3u : 0u), "partial double accepted");
}

void test(Image& image) {
    Module mod(image);
    test_views(image, mod, false);
    test_views(image, mod, true);
    const auto& powers = find(image, "System.Decimal+DecCalc", "get_UInt32Powers10");
    const auto& cmp = find(image, "System.Decimal+DecCalc", "VarDecCmpSub");
    const auto& item = find(image, "System.ReadOnlySpan`1", "get_Item");
    test_round_table(image, mod, item, false);
    test_round_table(image, mod, item, true);
    LinkedFunction origin, span;
    setup(mod, powers, origin, {});
    setup(mod, item, span, {Kind::LinkedU32SpanAddress});
    expect(origin.slots.result == 0x15 && origin.slots.parameters.empty() &&
               indirect::equal(origin.function.signature, {{Kind::LinkedU32Span}, {}, false}),
           "getter shape");
    expect(span.slots.result == 0x10 && span.slots.parameters == std::vector<uint8_t>{8} &&
               indirect::equal(span.function.signature, {{Kind::LinkedU32Reference}, {{Kind::I32}}, true}),
           "item shape");
    LinkedSignature untouched;
    untouched.result = 97;
    expect(!linked_span_signature(mod, cmp, untouched) && untouched.result == 97, "wrong method accepted");
    std::vector<Type> locals = {{Kind::Boolean}};
    expect(!linked_span_locals(mod, powers, locals) && locals.front().kind == Kind::Boolean,
           "empty locals accepted");
    expect(linked_span_locals(mod, cmp, locals), "closed span locals");
    const std::vector<Type> wanted = {{Kind::I32},    {Kind::I32},    {Kind::I64},          {Kind::I32, 9},
                                      {Kind::I64},    {Kind::I32, 9}, {Kind::I32, 9},       {Kind::I64},
                                      {Kind::I32, 9}, {Kind::I64},    {Kind::LinkedU32Span}};
    expect(locals == wanted, "locals mismatch");
    const auto localblob = mod.tables.blob(mod.tables.get(17, cmp.local_signature & 0xffffffu, 0));
    auto& localarg = image.bytes.at(localblob.offset + localblob.size - 1);
    auto keep = localarg;
    localarg = 8;
    expect(!linked_span_locals(mod, cmp, locals) && locals == wanted, "int32 span local accepted");
    localarg = keep;
    std::cout << "PASS locals " << locals.size() << std::endl;
    Function comparison;
    comparison.method = &cmp;
    decode(mod, comparison);
    uint32_t ref = 0;
    for (const auto& ins : comparison.code) {
        if (ins.op == 0x28 && (ins.operand >> 24) == 10) {
            expect(linked_span_method(mod, ins.operand) == &item, "MemberRef failed");
            ref = ins.operand;
        }
    }
    expect(ref != 0 && !linked_span_method(mod, item.token), "method kind");
    const auto parent = mod.tables.get(10, ref & 0xffffffu, 0);
    const auto spec = mod.tables.blob(mod.tables.get(27, parent >> 3, 0));
    auto& arg = image.bytes.at(spec.offset + spec.size - 1);
    keep = arg;
    arg = 8;
    expect(!linked_span_method(mod, ref), "int32 owner accepted");
    arg = keep;
    auto& modreq = image.bytes.at(item.signature_offset + 2);
    keep = modreq;
    modreq = 0x20;
    expect(!linked_span_signature(mod, item, untouched) && untouched.result == 97, "accepted modopt");
    modreq = keep;
    std::cout << "PASS get_Item closed owner and required modifier" << std::endl;
    unsigned fields = 0;
    for (const auto& ins : span.function.code) {
        if (ins.op != 0x7b) continue;
        LinkedEdge edge;
        edge.service = &powers;
        edge.text = u"old";
        edge.data = {5};
        expect(linked_span_field(span, ins, edge), "field resolution");
        expect(edge.kind == LinkedKind::LoadField && !edge.service && !edge.target && edge.text.empty() &&
                   edge.data.empty(),
               "dirty field state");
        const bool length = mod.tables.string(mod.tables.get(10, ins.operand & 0xffffffu, 1)) == "_length";
        expect(edge.field == (length ? LinkedField::SpanLength : LinkedField::SpanReference), "wrong field");
        expect(indirect::equal(
                   edge.signature,
                   {{length ? Kind::I32 : Kind::LinkedU32Reference}, {{Kind::LinkedU32SpanAddress}}, false}),
               "field shape");
        expect(linked_span_field(span, ins, edge), "not reentrant");
        auto wrong = ins;
        wrong.op = 0x7d;
        expect(!linked_span_field(span, wrong, edge), "writable field accepted");
        expect(!linked_span_field(origin, ins, edge), "wrong field owner");
        expect(!linked_span_method(mod, ins.operand), "field accepted as method");
        const auto ts = mod.tables.get(10, ins.operand & 0xffffffu, 0);
        const auto p = mod.tables.blob(mod.tables.get(27, ts >> 3, 0));
        auto& slot = image.bytes.at(p.offset + p.size - 2);
        keep = slot;
        slot = 0x1e;
        bool rejected = false;
        try {
            rejected = !linked_span_field(span, ins, edge);
        } catch (const md::ParseError& e) {
            rejected = e.status == 3;
        }
        expect(rejected, "field !!0 accepted");
        slot = keep;
        const auto type = span.function.owner & 0xffffffu;
        const auto start = mod.tables.get(2, type, 4);
        const auto end = mod.tables.get(2, type + 1, 4);
        unsigned fieldcount = 0;
        for (auto i = start; i < end; ++i) {
            if (mod.tables.string(mod.tables.get(4, i, 1)) !=
                mod.tables.string(mod.tables.get(10, ins.operand & 0xffffffu, 1)))
                continue;
            ++fieldcount;
            auto& access = image.bytes.at(mod.tables.offset(4, i, 0));
            keep = access;
            access ^= 0x10;
            expect(!linked_span_field(span, ins, edge), "accepted static field");
            access = keep;
            auto& sig = image.bytes.at(mod.tables.offset(4, i, 2));
            keep = sig;
            sig = image.bytes.at(mod.tables.offset(4, (start == i ? start + 1 : start), 2));
            bool stopped = false;
            try {
                stopped = !linked_span_field(span, ins, edge);
            } catch (const md::ParseError& e) {
                stopped = e.status == 3;
            }
            expect(stopped, "accepted different declaration");
            sig = keep;
        }
        expect(fieldcount == 1, "wrong field count");
        expect(linked_span_field(span, ins, edge), "field restoration");
        ++fields;
    }
    expect(fields == 2, "field count");
    std::cout << "PASS both fields and !0 versus !!0" << std::endl;
    test_service(mod, origin, span, true);
    test_service(mod, span, origin, false);
    image.assembly_name = "Other";
    expect(!linked_span_method(mod, ref) && !linked_span_signature(mod, item, untouched) &&
               !linked_span_locals(mod, cmp, locals),
           "foreign assembly accepted");
    std::cout << "PASS " << checks << " assertions" << std::endl;
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 2) return 2;
        std::ifstream in(argv[1], std::ios::binary | std::ios::ate);
        const auto n = in.tellg();
        if (!in || n <= 0) return 1;
        in.seekg(0);
        std::vector<uint8_t> bytes(static_cast<size_t>(n));
        if (!in.read(reinterpret_cast<char*>(bytes.data()), n)) return 1;
        auto image = md::parse_image(bytes.data(), bytes.size());
        test(image);
    } catch (const md::ParseError& e) {
        std::cerr << "metadata error " << e.status << " @" << e.offset << " " << e.reason << std::endl;
        return 1;
    } catch (const std::exception& e) {
        std::cerr << "failed " << checks << " " << e.what() << std::endl;
        return 1;
    }
    return 0;
}
