// Included from xml_settings.inc. All LINQ to XML objects, including names,
// live in the invocation's bounded arena. No node stores a pointer into it.
namespace xml_tree {
using namespace xml_settings;

bool projected(uint32_t owner) {
    return owner == XText || owner == XComment || owner == XDeclaration ||
           (owner >= XName && owner <= XDocument);
}

bool node(uint32_t owner) {
    return owner == XText || owner == XComment || owner == XCData || owner == XProcessingInstruction ||
           owner == XNode || owner == XContainer || owner == XElement || owner == XDocument;
}

enum Action : uint32_t {
    Construct, Decl, SetDecl, Version, Encoding, Standalone, Identify, Different, FromString, FromNullable, FromParts, AddName, Resolve,
    NoneSpace, XmlSpace, XmlnsSpace, NamespaceString, LocalString, NameSpace,
    NameOf, Rename, ValueOf, ChangeValue, NullableValue, SetField, SetChild,
    AddLast, AddHead, ClearNodes, ClearAttributes, ClearAll, FirstAttr, LastAttr,
    FirstNode, LastNode, Previous, Next, FindAttribute, FindElement, IsEmpty,
    IsDeclaration, DefaultSpace, FindSpace, FindPrefix, Parent, Document, BaseUri,
    NodeType, Target, ChangeTarget, Remove, Serialize, DeepEquals, Parse, Root
};

// Object arguments have a deliberately restricted stack projection. Only
// strings and null pass verification. Object arrays and boxed values do not.
enum Atom : uint32_t {
    NoArg = 100, VoidResult, BooleanResult, StringType, StringObject, NodeEnum, LoadEnum, SaveEnum
};

struct Member {
    uint32_t owner;
    std::string_view name;
    Action action;
    uint32_t result;
    uint32_t first = NoArg;
    uint32_t second = NoArg;
    bool is_static = false;
};

constexpr Member members[] = {
    {XNamespace, "Get", FromString, XNamespace, StringType, NoArg, true},
    {XNamespace, "op_Implicit", FromNullable, XNamespace, StringType, NoArg, true},
    {XNamespace, "op_Addition", AddName, XName, XNamespace, StringType, true},
    {XNamespace, "op_Equality", Identify, BooleanResult, XNamespace, XNamespace, true},
    {XNamespace, "op_Inequality", Different, BooleanResult, XNamespace, XNamespace, true},
    {XNamespace, "GetName", Resolve, XName, StringType},
    {XNamespace, "get_NamespaceName", NamespaceString, StringType},
    {XNamespace, "get_None", NoneSpace, XNamespace, NoArg, NoArg, true},
    {XNamespace, "get_Xml", XmlSpace, XNamespace, NoArg, NoArg, true},
    {XNamespace, "get_Xmlns", XmlnsSpace, XNamespace, NoArg, NoArg, true},
    {XName, "Get", FromString, XName, StringType, NoArg, true},
    {XName, "Get", FromParts, XName, StringType, StringType, true},
    {XName, "op_Implicit", FromNullable, XName, StringType, NoArg, true},
    {XName, "op_Equality", Identify, BooleanResult, XName, XName, true},
    {XName, "op_Inequality", Different, BooleanResult, XName, XName, true},
    {XName, "get_Namespace", NameSpace, XNamespace},
    {XName, "get_NamespaceName", NamespaceString, StringType},
    {XName, "get_LocalName", LocalString, StringType},
    {XProcessingInstruction, ".ctor", Construct, VoidResult, StringType, StringType},
    {XProcessingInstruction, ".ctor", Construct, VoidResult, XProcessingInstruction},
    {XProcessingInstruction, "get_Target", Target, StringType},
    {XProcessingInstruction, "set_Target", ChangeTarget, VoidResult, StringType},
    {XProcessingInstruction, "get_Data", ValueOf, StringType},
    {XProcessingInstruction, "set_Data", ChangeValue, VoidResult, StringType},
    {XText, ".ctor", Construct, VoidResult, StringType},
    {XText, ".ctor", Construct, VoidResult, XText},
    {XText, "get_Value", ValueOf, StringType},
    {XText, "set_Value", ChangeValue, VoidResult, StringType},
    {XCData, ".ctor", Construct, VoidResult, StringType},
    {XCData, ".ctor", Construct, VoidResult, XCData},
    {XComment, ".ctor", Construct, VoidResult, StringType},
    {XComment, ".ctor", Construct, VoidResult, XComment},
    {XComment, "get_Value", ValueOf, StringType},
    {XComment, "set_Value", ChangeValue, VoidResult, StringType},
    {XAttribute, ".ctor", Construct, VoidResult, XAttribute},
    {XAttribute, ".ctor", Construct, VoidResult, XName, StringObject},
    {XAttribute, "get_Name", NameOf, XName},
    {XAttribute, "get_Value", ValueOf, StringType},
    {XAttribute, "set_Value", ChangeValue, VoidResult, StringType},
    {XAttribute, "SetValue", ChangeValue, VoidResult, StringObject},
    {XAttribute, "get_IsNamespaceDeclaration", IsDeclaration, BooleanResult},
    {XAttribute, "get_NextAttribute", Next, XAttribute},
    {XAttribute, "get_PreviousAttribute", Previous, XAttribute},
    {XAttribute, "Remove", Remove, VoidResult},
    {XAttribute, "op_Explicit", NullableValue, StringType, XAttribute, NoArg, true},
    {XElement, ".ctor", Construct, VoidResult, XName},
    {XElement, ".ctor", Construct, VoidResult, XElement},
    {XElement, ".ctor", Construct, VoidResult, XName, StringObject},
    {XElement, "get_Name", NameOf, XName},
    {XElement, "set_Name", Rename, VoidResult, XName},
    {XElement, "get_Value", ValueOf, StringType},
    {XElement, "set_Value", ChangeValue, VoidResult, StringType},
    {XElement, "SetValue", ChangeValue, VoidResult, StringObject},
    {XElement, "get_IsEmpty", IsEmpty, BooleanResult},
    {XElement, "get_HasAttributes", FirstAttr, BooleanResult},
    {XElement, "get_HasElements", FindElement, BooleanResult},
    {XElement, "get_FirstAttribute", FirstAttr, XAttribute},
    {XElement, "get_LastAttribute", LastAttr, XAttribute},
    {XElement, "Attribute", FindAttribute, XAttribute, XName},
    {XElement, "SetAttributeValue", SetField, VoidResult, XName, StringObject},
    {XElement, "SetElementValue", SetChild, VoidResult, XName, StringObject},
    {XElement, "RemoveAttributes", ClearAttributes, VoidResult},
    {XElement, "RemoveAll", ClearAll, VoidResult},
    {XElement, "GetDefaultNamespace", DefaultSpace, XNamespace},
    {XElement, "GetNamespaceOfPrefix", FindSpace, XNamespace, StringType},
    {XElement, "GetPrefixOfNamespace", FindPrefix, StringType, XNamespace},
    {XElement, "op_Explicit", NullableValue, StringType, XElement, NoArg, true},
    {XElement, "Parse", Parse, XElement, StringType, NoArg, true},
    {XElement, "Parse", Parse, XElement, StringType, LoadEnum, true},
    {XContainer, "Add", AddLast, VoidResult, StringObject},
    {XContainer, "AddFirst", AddHead, VoidResult, StringObject},
    {XContainer, "Element", FindElement, XElement, XName},
    {XContainer, "get_FirstNode", FirstNode, XNode},
    {XContainer, "get_LastNode", LastNode, XNode},
    {XContainer, "RemoveNodes", ClearNodes, VoidResult},
    {XNode, "get_PreviousNode", Previous, XNode},
    {XNode, "get_NextNode", Next, XNode},
    {XNode, "Remove", Remove, VoidResult},
    {XNode, "ToString", Serialize, StringType, SaveEnum},
    {XNode, "DeepEquals", DeepEquals, BooleanResult, XNode, XNode, true},
    {XObject, "get_Document", Document, XDocument},
    {XObject, "get_Parent", Parent, XElement},
    {XObject, "get_BaseUri", BaseUri, StringType},
    {XObject, "get_NodeType", NodeType, NodeEnum},
    {XDocument, ".ctor", Construct, VoidResult},
    {XDocument, ".ctor", Construct, VoidResult, XDocument},
    {XDocument, "Parse", Parse, XDocument, StringType, NoArg, true},
    {XDocument, "Parse", Parse, XDocument, StringType, LoadEnum, true},
    {XDocument, "get_Root", Root, XElement},
    {XDocument, "get_Declaration", Decl, XDeclaration},
    {XDocument, "set_Declaration", SetDecl, VoidResult, XDeclaration},
    {XDeclaration, ".ctor", Construct, VoidResult, XDeclaration},
    {XDeclaration, "get_Version", Version, StringType},
    {XDeclaration, "set_Version", Version, VoidResult, StringType},
    {XDeclaration, "get_Encoding", Encoding, StringType},
    {XDeclaration, "set_Encoding", Encoding, VoidResult, StringType},
    {XDeclaration, "get_Standalone", Standalone, StringType},
    {XDeclaration, "set_Standalone", Standalone, VoidResult, StringType},
};

bool component(Shape& raw, uint32_t tag, Type& value) {
    uint32_t token = 0;
    if (tag < xml_settings_count) {
        value = {Kind::XmlSettings, tag};
        return raw.take({0x12}) && raw.type_ref(token) &&
               xml_settings_type(raw.module(), token & 0xffffffu) == value;
    }
    if (tag == VoidResult) return raw.take({1});
    if (tag == StringType || tag == StringObject) {
        value = {Kind::String};
        return tag == StringObject ? raw.take({0x1c}) : raw.take({14});
    }
    value = {Kind::I32};
    if (tag == BooleanResult) return raw.take({2});
    if (!raw.take({0x11}) || !raw.type_ref(token)) return false;
    if (tag == NodeEnum)
        return assembly_type_ref(raw.module(), token & 0xffffffu, "XmlNodeType", "System.Xml", xml_scope);
    return assembly_type_ref(raw.module(), token & 0xffffffu, tag == SaveEnum ? "SaveOptions" : "LoadOptions",
                             "System.Xml.Linq", document_scope);
}

bool bind_tree(const BindingRequest& request, Type owner, Call& result) {
    // Use the existing XmlConvert path after extracting the verified node text.
    if (request.name == "op_Explicit" && (owner.token == XElement || owner.token == XAttribute)) {
        for (const uint8_t to : std::array<uint8_t, 9>{2, 8, 9, 10, 11, 12, 13, decimal, duration}) {
            auto raw = request.shape;
            if (!raw.take({0, 1}) || !consume(raw, to) || !same_owner(raw, request.module, owner)) continue;
            result = {{project(to), {owner}, false}, {}, request.token, Builtin::ConvertValue,
                      xml_value_base + (uint32_t{to} << 8) + text};
            return true;
        }
    }
    if (owner.token == XDeclaration && request.name == ".ctor" && request.shape.end({0x20, 3, 1, 14, 14, 14})) {
        result = {{{}, {{Kind::String}, {Kind::String}, {Kind::String}}, true}, owner, request.token,
                  Builtin::XmlSettings, Construct};
        return true;
    }
    for (const auto& item : members) {
        if (item.owner != owner.token || item.name != request.name) continue;
        auto raw = request.shape;
        Signature sig;
        sig.instance = !item.is_static;
        const uint8_t count = item.second != NoArg ? 2 : item.first != NoArg ? 1 : 0;
        if (!raw.take({static_cast<uint8_t>(sig.instance ? 0x20 : 0), count}) ||
            !component(raw, item.result, sig.result)) continue;
        sig.parameters.resize(count);
        if ((count && !component(raw, item.first, sig.parameters[0])) ||
            (count == 2 && !component(raw, item.second, sig.parameters[1])) || !raw.end()) continue;
        result = {std::move(sig), owner, request.token, Builtin::XmlSettings, item.action};
        return true;
    }
    return false;
}
}  // namespace xml_tree

#include "vm/typed/xml_reader_bind.inc"

bool xml_disposable(Type type) {
    return type.kind == Kind::XmlSettings &&
           (type.token == xml_settings::XmlReader || type.token == xml_settings::XmlTextReader ||
            type.token == xml_settings::XmlWriter || type.token == xml_settings::XmlTextWriter ||
            type.token == xml_settings::DomNodeReader || type.token == xml_settings::DictionaryReader ||
            type.token == xml_settings::DictionaryWriter);
}

#include "vm/typed/xml_dom_bind.inc"

bool xml_settings_assignable(uint32_t expected, uint32_t actual) {
    using namespace xml_settings;
    if (expected == XmlReader && actual == DictionaryReader) return true;
    if (expected == XmlWriter && actual == DictionaryWriter) return true;
    if (expected >= DomDocument) return xml_dom::assignable(expected, actual);
    if (expected == IXmlNamespaceResolver) return actual == XmlNamespaceManager || actual == XPathNavigator;
    if (expected == IXPathNavigable) return actual == XPathDocument || actual == XPathNavigator;
    if (expected == XPathItem) return actual == XPathNavigator;
    if (expected == XmlReader) return actual == XmlTextReader || actual == DomNodeReader;
    if (expected == XmlWriter) return actual == XmlTextWriter;
    if (expected == XmlNameTable) return actual == NameTable;
    if (expected == XText) return actual == XCData;
    if (expected == XContainer) return actual == XElement || actual == XDocument;
    if (expected == XNode) return xml_tree::node(actual);
    return expected == XObject && (actual == XAttribute || xml_tree::node(actual));
}

#include "vm/typed/xml_navigation_bind.inc"

class XmlSettingsValues::Tree {
    using Id = uint32_t;
    enum Slot : size_t {
        Content, Label, Owner, Prev, NextLink, Head, Tail, FirstField, LastField, ExplicitEnd, LexicalPrefix, QuoteMark,
        DeclarationId, VersionId, EncodingId, StandaloneId, XPathTextKind,
        DomDocumentId, DomKind, DomFlags, DomTable, DomImpl, DomList, DomAttrs
    };
    XmlSettingsValues& arena_;
    StringPool& strings_;
    static constexpr Text xml_uri = u"http://www.w3.org/XML/1998/namespace";
    static constexpr Text xmlns_uri = u"http://www.w3.org/2000/xmlns/";
    static constexpr size_t max_text = 0x100000;
    static constexpr unsigned max_depth = 64;

    [[noreturn]] static void invalid() { throw StorageError{6, "System.ArgumentException"}; }
    [[noreturn]] static void malformed() { throw StorageError{6, "System.Xml.XmlException"}; }
    [[noreturn]] static void unsupported_tree() { throw StorageError{5, "unsupported XML content"}; }
    [[noreturn]] static void exhausted() { throw StorageError{7, "XML tree limit"}; }
    static Id required(Id id) {
        if (!id) throw StorageError{6, "System.ArgumentNullException"};
        return id;
    }
    Id str(Text value) { return strings_.create(value); }
    Text read(Id id) const { return strings_.text(id); }
    Record& entry(Id id) const {
        if (!id) throw StorageError{6, "System.NullReferenceException"};
        if (id > arena_.values_.size() || !xml_tree::projected(arena_.values_[id - 1].owner))
            throw StorageError{3, "invalid XML node handle"};
        return arena_.values_[id - 1];
    }
    Id kind(Id id) const { return entry(id).owner; }
    Id at(Id id, Slot slot) const { return static_cast<Id>(entry(id).fields[slot]); }
    void put(Id id, Slot slot, Id value) { entry(id).fields[slot] = value; }
    Id make(Id tag, Id content = 0, Id label = 0) {
        return arena_.add({tag, {content, label}});
    }

    // A name references a canonical namespace handle. Both tables are scoped
    // to this invocation so equality is independent of StringPool identities.
    Id intern(Id tag, Text value, Id ns) {
        for (size_t i = 0; i < arena_.values_.size(); ++i) {
            const auto& row = arena_.values_[i];
            if (row.owner == tag && row.fields[Label] == ns &&
                read(static_cast<Id>(row.fields[Content])) == value) return static_cast<Id>(i + 1);
        }
        return make(tag, str(value), ns);
    }
    Id space(Text uri) { return intern(xml_settings::XNamespace, uri, 0); }
    Id name(Text local, Id ns) {
        check(CheckLocal, local);
        return intern(xml_settings::XName, local, ns);
    }
    Id expanded(Text input) {
        if (!input.empty() && input.front() == u'{') {
            const size_t end = input.rfind(u'}');
            if (end == Text::npos || end <= 1 || end + 1 == input.size()) invalid();
            return name(input.substr(end + 1), space(input.substr(1, end - 1)));
        }
        return name(input, space(u""));
    }
    Text local_name(Id label) const { return read(at(label, Content)); }
    Text uri_of(Id label) const { return read(at(at(label, Label), Content)); }
    bool declaration(Id label) const {
        const auto uri = uri_of(label);
        return uri == xmlns_uri || (uri.empty() && local_name(label) == u"xmlns");
    }
    void validate_field(Id label, Id content) const {
        if (!declaration(label)) return;
        const auto prefix = uri_of(label).empty() ? Text{} : local_name(label);
        const auto uri = read(content);
        if (prefix == u"xmlns" || uri == xmlns_uri || (!prefix.empty() && uri.empty()) ||
            ((prefix == u"xml") != (uri == xml_uri))) invalid();
    }
    void validate_target(Id value) const {
        const Text input = read(required(value));
        check(CheckLocal, input);
        if (input.size() == 3 && (input[0] | 32) == 'x' && (input[1] | 32) == 'm' &&
            (input[2] | 32) == 'l') invalid();
    }
    // Attributes and child nodes have separate lists. Every insertion is a
    // newly allocated or detached value; no reference can introduce a cycle.
    void attach(Id parent, Id id, bool front = false) {
        const bool field = kind(id) == xml_settings::XAttribute;
        const Slot near_slot = field ? FirstField : Head;
        const Slot far_slot = field ? LastField : Tail;
        const Id adjacent = at(parent, front ? near_slot : far_slot);
        put(id, Owner, parent);
        put(id, front ? NextLink : Prev, adjacent);
        if (adjacent) put(adjacent, front ? Prev : NextLink, id);
        else put(parent, front ? far_slot : near_slot, id);
        put(parent, front ? near_slot : far_slot, id);
        if (!field) put(parent, ExplicitEnd, 0);
    }
    void detach(Id id) {
        const Id parent = at(id, Owner);
        if (!parent) throw StorageError{6, "System.InvalidOperationException"};
        const bool field = kind(id) == xml_settings::XAttribute;
        const Id before = at(id, Prev), after = at(id, NextLink);
        if (before) put(before, NextLink, after);
        else put(parent, field ? FirstField : Head, after);
        if (after) put(after, Prev, before);
        else put(parent, field ? LastField : Tail, before);
        put(id, Owner, 0);
        put(id, Prev, 0);
        put(id, NextLink, 0);
    }
    void clear(Id parent, bool fields) {
        const Slot slot = fields ? FirstField : Head;
        while (const auto id = at(parent, slot)) detach(id);
        if (!fields) put(parent, ExplicitEnd, 0);
    }
    Id find(Id parent, Id label, bool field) const {
        for (Id i = at(parent, field ? FirstField : Head); i; i = at(i, NextLink))
            if ((field || kind(i) == xml_settings::XElement) && (!label || at(i, Label) == label)) return i;
        return 0;
    }
    static void append(std::u16string& out, Text value) {
        if (value.size() > max_text - out.size()) exhausted();
        out.append(value);
    }
    void insert_text(Id id, Id value, bool front) {
        using namespace xml_settings;
        if (!value) return;
        const Text input = read(value);
        if (kind(id) == XDocument) {
            for (const auto unit : input) if (!whitespace(unit)) invalid();
        }
        if (input.empty()) {
            if (!at(id, Head) && kind(id) == XElement) put(id, ExplicitEnd, 1);
            return;
        }
        const auto existing = at(id, front ? Head : Tail);
        if (existing && kind(existing) == XText) {
            const auto previous = at(existing, Content);
            put(existing, Content, front ? strings_.concat(value, previous) : strings_.concat(previous, value));
        } else {
            attach(id, make(XText, value), front);
        }
    }
    void replace(Id id, Id value) {
        required(value);
        if (kind(id) == xml_settings::XElement) {
            clear(id, false);
            insert_text(id, value, false);
        } else {
            if (kind(id) == xml_settings::XAttribute) validate_field(at(id, Label), value);
            put(id, Content, value);
        }
    }
    void set(Id parent, Id label, Id value, bool field) {
        const auto old = find(parent, required(label), field);
        if (!value) {
            if (old) detach(old);
        } else if (old) {
            replace(old, value);
        } else {
            const Id item = make(field ? xml_settings::XAttribute : xml_settings::XElement, 0, label);
            replace(item, value);
            attach(parent, item);
        }
    }
    void collect(Id id, std::u16string& out, unsigned depth) const {
        using namespace xml_settings;
        if (depth > max_depth) exhausted();
        for (Id i = at(id, Head); i; i = at(i, NextLink)) {
            if (kind(i) == XElement) collect(i, out, depth + 1);
            if (kind(i) == XText || kind(i) == XCData) append(out, read(at(i, Content)));
        }
    }
    Id content_of(Id id) {
        if (kind(id) != xml_settings::XElement) return at(id, Content);
        std::u16string out;
        collect(id, out, 0);
        return str(out);
    }
    Id duplicate(Id id, unsigned depth = 0) {
        if (depth > max_depth) exhausted();
        const Id copy = make(kind(id), at(id, Content), at(id, Label));
        put(copy, ExplicitEnd, at(id, ExplicitEnd));
        for (const auto slot : {VersionId, EncodingId, StandaloneId, LexicalPrefix, QuoteMark})
            put(copy, slot, at(id, slot));
        const auto declaration_id = at(id, DeclarationId);
        if (declaration_id) put(copy, DeclarationId, duplicate(declaration_id, depth + 1));
        for (Slot slot : {FirstField, Head})
            for (Id i = at(id, slot); i; i = at(i, NextLink)) attach(copy, duplicate(i, depth + 1));
        return copy;
    }
    bool equals_tree(Id a, Id b, unsigned depth = 0) const {
        if (depth > max_depth) exhausted();
        if (a == b) return true;
        if (!a || !b || kind(a) != kind(b) || at(a, ExplicitEnd) != at(b, ExplicitEnd)) return false;
        if (kind(a) == xml_settings::XProcessingInstruction) {
            if (read(at(a, Label)) != read(at(b, Label))) return false;
        } else if (at(a, Label) != at(b, Label)) return false;
        if (!strings_.equal(at(a, Content), at(b, Content))) return false;
        for (Slot slot : {FirstField, Head}) {
            Id i = at(a, slot), j = at(b, slot);
            for (; i && j; i = at(i, NextLink), j = at(j, NextLink))
                if (!equals_tree(i, j, depth + 1)) return false;
            if (i || j) return false;
        }
        return true;
    }
    Id lookup(Id id, Text prefix) {
        if (prefix == u"xml") return space(xml_uri);
        if (prefix == u"xmlns") return space(xmlns_uri);
        const Id label = prefix.empty() ? name(u"xmlns", space(u"")) : name(prefix, space(xmlns_uri));
        for (; id; id = at(id, Owner)) {
            const auto word = find(id, label, true);
            if (word) return space(read(at(word, Content)));
        }
        return prefix.empty() ? space(u"") : 0;
    }
    Id prefix_for(Id id, Id ns) {
        const auto uri = read(at(ns, Content));
        for (Id element = id; element; element = at(element, Owner)) {
            for (Id i = at(element, FirstField); i; i = at(i, NextLink)) {
                const Id label = at(i, Label);
                if (uri_of(label) != xmlns_uri || read(at(i, Content)) != uri) continue;
                if (lookup(id, local_name(label)) == ns) return at(label, Content);
            }
        }
        if (uri == xml_uri) return str(u"xml");
        if (uri == xmlns_uri) return str(u"xmlns");
        return 0;
    }

#include "vm/typed/xml_tree_text.inc"

public:
#include "vm/typed/xml_reader.inc"
#include "vm/typed/xml_navigation.inc"
#include "vm/typed/xml_dom.inc"

    Id standalone(Id document) {
        const auto decl = at(document, DeclarationId);
        return decl ? at(decl, StandaloneId) : 0;
    }
    Id scalar(Id id) { return content_of(id); }
    Tree(XmlSettingsValues& arena, StringPool& strings) : arena_(arena), strings_(strings) {}
    uint32_t invoke(const Call& call, Id receiver, Id a, Id b, Id c);
};

uint32_t XmlSettingsValues::conversion_text(const Call& call, uint32_t id, StringPool& strings) {
    using namespace xml_settings;
    if (call.signature.parameters.size() != 1 || call.signature.parameters[0].kind != Kind::XmlSettings ||
        call.id < xml_value_base) throw StorageError{3, "invalid XML conversion"};
    const auto owner = call.signature.parameters[0].token;
    if (owner != XElement && owner != XAttribute) throw StorageError{3, "invalid XML conversion owner"};
    if (!id) throw StorageError{6, "System.ArgumentNullException"};
    get(id, owner);
    const auto value = Tree(*this, strings).scalar(id);
    // Explicit boolean casts on LINQ to XML nodes accept mixed-case true and false.
    if ((call.id - xml_value_base) >> 8 == 2) {
        auto lowered = strings.text(value);
        for (auto& unit : lowered)
            if (unit >= u'A' && unit <= u'Z') unit = static_cast<char16_t>(unit + 32);
        return strings.create(lowered);
    }
    return value;
}

uint32_t XmlSettingsValues::Tree::invoke(const Call& call, Id receiver, Id a, Id b, Id c) {
    using namespace xml_tree;
    const auto tag = call.owner.token;
    const auto action = static_cast<Action>(call.id);
    if (call.signature.instance && action != Construct) {
        const auto actual = kind(receiver);
        if (actual != tag && !xml_settings_assignable(tag, actual))
            throw StorageError{3, "invalid XML tree receiver"};
    }
    switch (action) {
    case Construct:
        if (call.signature.parameters.empty()) return make(XDocument);
        if (call.signature.parameters[0] == call.owner) return duplicate(required(a));
        if (tag == XDeclaration) {
            const auto decl = make(XDeclaration);
            put(decl, VersionId, a);
            put(decl, EncodingId, b);
            put(decl, StandaloneId, c);
            return decl;
        }
        if (tag == XElement || tag == XAttribute) {
            const auto id = make(tag, 0, required(a));
            if (tag == XAttribute || b) replace(id, b);
            return id;
        }
        if (tag == XProcessingInstruction) {
            validate_target(a);
            return make(tag, required(b), a);
        }
        return make(tag, required(a));
    case Decl: return at(receiver, DeclarationId);
    case SetDecl: put(receiver, DeclarationId, a); return 0;
    case Version: case Encoding: case Standalone: {
        const Slot slot = action == Version ? VersionId : action == Encoding ? EncodingId : StandaloneId;
        if (call.signature.parameters.empty()) return at(receiver, slot);
        put(receiver, slot, a);
        return 0;
    }
    case Identify: return a == b;
    case Different: return a != b;
    case FromString: case FromNullable:
        if (action == FromNullable && !a) return 0;
        return tag == XName ? expanded(read(required(a))) : space(read(required(a)));
    case FromParts: return name(read(required(a)), space(read(required(b))));
    case AddName: return name(read(required(b)), required(a));
    case Resolve: return name(read(required(a)), receiver);
    case NoneSpace: return space(u"");
    case XmlSpace: return space(xml_uri);
    case XmlnsSpace: return space(xmlns_uri);
    case NamespaceString: return at(tag == XName ? at(receiver, Label) : receiver, Content);
    case LocalString: return at(receiver, Content);
    case NameSpace: case NameOf: case Target: return at(receiver, Label);
    case Rename: put(receiver, Label, required(a)); return 0;
    case ChangeTarget: validate_target(a); put(receiver, Label, a); return 0;
    case ValueOf: return content_of(receiver);
    case ChangeValue: replace(receiver, a); return 0;
    case NullableValue: return a ? content_of(a) : 0;
    case SetField: case SetChild: set(receiver, a, b, action == SetField); return 0;
    case AddLast: case AddHead: insert_text(receiver, a, action == AddHead); return 0;
    case ClearAll: clear(receiver, true); clear(receiver, false); return 0;
    case ClearNodes: case ClearAttributes: clear(receiver, action == ClearAttributes); return 0;
    case FirstAttr:
        return call.signature.result.kind == Kind::I32 ? at(receiver, FirstField) != 0 : at(receiver, FirstField);
    case LastAttr: return at(receiver, LastField);
    case FirstNode: return at(receiver, Head);
    case LastNode: return at(receiver, Tail);
    case Previous: return at(receiver, Prev);
    case Next: return at(receiver, NextLink);
    case FindAttribute: return a ? find(receiver, a, true) : 0;
    case FindElement:
        if (call.signature.parameters.empty()) return find(receiver, 0, false) != 0;
        return a ? find(receiver, a, false) : 0;
    case IsEmpty: return !at(receiver, Head) && !at(receiver, ExplicitEnd);
    case IsDeclaration: return declaration(at(receiver, Label));
    case DefaultSpace: return lookup(receiver, u"");
    case FindSpace:
        if (read(required(a)).empty()) invalid();
        return lookup(receiver, read(a));
    case FindPrefix: return prefix_for(receiver, required(a));
    case Parent: {
        const auto parent = at(receiver, Owner);
        return parent && kind(parent) == XElement ? parent : 0;
    }
    case Document:
        while (at(receiver, Owner)) receiver = at(receiver, Owner);
        return kind(receiver) == XDocument ? receiver : 0;
    case BaseUri: return str(u"");
    case NodeType:
        switch (kind(receiver)) {
        case XElement: return 1;
        case XAttribute: return 2;
        case XText: return 3;
        case XCData: return 4;
        case XProcessingInstruction: return 7;
        case XComment: return 8;
        case XDocument: return 9;
        default: throw StorageError{3, "invalid XML node type"};
        }
    case Remove: detach(receiver); return 0;
    case Serialize: return serialize(receiver, a);
    case DeepEquals: return equals_tree(a, b);
    case Parse: return parse(read(required(a)), b, tag == XDocument);
    case Root: return find(receiver, 0, false);
    }
    throw StorageError{3, "invalid XML tree operation"};
}

