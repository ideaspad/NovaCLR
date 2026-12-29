// MemberRef matching for the bounded in-memory pull readers. In particular,
// no string/URI or stream overload of XmlReader.Create binds as a TextReader.
namespace xml_cursor {
using namespace xml_settings;

enum Operation : uint32_t {
    Ctor = 0, Open = 512, FromNode, Finish, Read, Skip, MoveToContent, ReadString,
    LookupNamespace, AttributeByName, AttributeByIndex, ToAttribute, ToIndex, ToFirst,
    ToNext, ToElement, ReadValue, Start, End, AtStart, ElementString, ContentText, ElementText,
    Descendant, Following, Sibling, Inner, Outer, AttributeCount, HasAttributes, HasValue,
    BaseUri, Depth, AtEnd, IsDefault, IsEmpty, LocalName, Qualified, Namespace, Prefix, Value,
    Quote, Space, Lang, NodeType, State, Table, Settings, Binary, ValueChunk, Resolve,
    ReadDtd, WriteDtd, ReadNormalization, WriteNormalization, Namespaces, SetNamespaces,
    ReadWhitespace, WriteWhitespace, ReadEntity, WriteEntity, Prohibit, SetProhibit,
    Subtree, CharChunk, ContentBase64, ContentBinHex, ElementBase64, ElementBinHex, ResolveNow,
    Numeric = 1024, NumericElement = 1056
};
enum Part : uint32_t {
    None = 100, VoidType, BoolType, IntType, TextType, CharType, Input, NodeEnum, StateEnum,
    SpaceEnum, ReaderEnum, DtdEnum, WhitespaceEnum, EntityEnum, CharBuffer, ByteBuffer
};
struct Api {
    uint32_t owner;
    std::string_view name;
    uint32_t op, result;
    uint32_t a = None, b = None, c = None;
};
constexpr Api api[] = {
    {XmlReader, "Create", Open, XmlReader, Input},
    {XmlReader, "Create", Open, XmlReader, Input, Reader},
    {XmlReader, "Create", Open, XmlReader, Input, Reader, TextType},
    {XNode, "CreateReader", FromNode, XmlReader},
    {XNode, "CreateReader", FromNode, XmlReader, ReaderEnum},
    {XmlTextReader, ".ctor", Ctor, VoidType, Input},
    {XmlTextReader, ".ctor", Ctor, VoidType, Input, XmlNameTable},
    {XmlTextReader, ".ctor", Ctor, VoidType, TextType, Input},
    {XmlTextReader, ".ctor", Ctor, VoidType, TextType, Input, XmlNameTable},
    {XmlTextReader, "get_DtdProcessing", ReadDtd, DtdEnum},
    {XmlTextReader, "set_DtdProcessing", WriteDtd, VoidType, DtdEnum},
    {XmlTextReader, "get_ProhibitDtd", Prohibit, BoolType},
    {XmlTextReader, "set_ProhibitDtd", SetProhibit, VoidType, BoolType},
    {XmlTextReader, "get_Normalization", ReadNormalization, BoolType},
    {XmlTextReader, "set_Normalization", WriteNormalization, VoidType, BoolType},
    {XmlTextReader, "get_Namespaces", Namespaces, BoolType},
    {XmlTextReader, "set_Namespaces", SetNamespaces, VoidType, BoolType},
    {XmlTextReader, "get_WhitespaceHandling", ReadWhitespace, WhitespaceEnum},
    {XmlTextReader, "set_WhitespaceHandling", WriteWhitespace, VoidType, WhitespaceEnum},
    {XmlTextReader, "get_EntityHandling", ReadEntity, EntityEnum},
    {XmlTextReader, "set_EntityHandling", WriteEntity, VoidType, EntityEnum},
    {XmlReader, "Close", Finish, VoidType},
    {XmlReader, "Dispose", Finish, VoidType},
    {XmlReader, "Read", Read, BoolType},
    {XmlReader, "ReadSubtree", Subtree, XmlReader},
    {XmlReader, "ResolveEntity", ResolveNow, VoidType},
    {XmlReader, "ReadValueChunk", CharChunk, IntType, CharBuffer, IntType, IntType},
    {XmlReader, "ReadContentAsBase64", ContentBase64, IntType, ByteBuffer, IntType, IntType},
    {XmlReader, "ReadContentAsBinHex", ContentBinHex, IntType, ByteBuffer, IntType, IntType},
    {XmlReader, "ReadElementContentAsBase64", ElementBase64, IntType, ByteBuffer, IntType, IntType},
    {XmlReader, "ReadElementContentAsBinHex", ElementBinHex, IntType, ByteBuffer, IntType, IntType},
    {XmlReader, "Skip", Skip, VoidType},
    {XmlReader, "MoveToContent", MoveToContent, NodeEnum},
    {XmlReader, "ReadString", ReadString, TextType},
    {XmlReader, "LookupNamespace", LookupNamespace, TextType, TextType},
    {XmlReader, "GetAttribute", AttributeByName, TextType, TextType},
    {XmlReader, "GetAttribute", AttributeByName, TextType, TextType, TextType},
    {XmlReader, "GetAttribute", AttributeByIndex, TextType, IntType},
    {XmlReader, "get_Item", AttributeByName, TextType, TextType},
    {XmlReader, "get_Item", AttributeByName, TextType, TextType, TextType},
    {XmlReader, "get_Item", AttributeByIndex, TextType, IntType},
    {XmlReader, "MoveToAttribute", ToAttribute, BoolType, TextType},
    {XmlReader, "MoveToAttribute", ToAttribute, BoolType, TextType, TextType},
    {XmlReader, "MoveToAttribute", ToIndex, VoidType, IntType},
    {XmlReader, "MoveToFirstAttribute", ToFirst, BoolType},
    {XmlReader, "MoveToNextAttribute", ToNext, BoolType},
    {XmlReader, "MoveToElement", ToElement, BoolType},
    {XmlReader, "ReadAttributeValue", ReadValue, BoolType},
    {XmlReader, "ReadStartElement", Start, VoidType},
    {XmlReader, "ReadStartElement", Start, VoidType, TextType},
    {XmlReader, "ReadStartElement", Start, VoidType, TextType, TextType},
    {XmlReader, "ReadEndElement", End, VoidType},
    {XmlReader, "IsStartElement", AtStart, BoolType},
    {XmlReader, "IsStartElement", AtStart, BoolType, TextType},
    {XmlReader, "IsStartElement", AtStart, BoolType, TextType, TextType},
    {XmlReader, "ReadElementString", ElementString, TextType},
    {XmlReader, "ReadElementString", ElementString, TextType, TextType},
    {XmlReader, "ReadElementString", ElementString, TextType, TextType, TextType},
    {XmlReader, "ReadContentAsString", ContentText, TextType},
    {XmlReader, "ReadElementContentAsString", ElementText, TextType},
    {XmlReader, "ReadElementContentAsString", ElementText, TextType, TextType, TextType},
    {XmlReader, "ReadToDescendant", Descendant, BoolType, TextType},
    {XmlReader, "ReadToDescendant", Descendant, BoolType, TextType, TextType},
    {XmlReader, "ReadToFollowing", Following, BoolType, TextType},
    {XmlReader, "ReadToFollowing", Following, BoolType, TextType, TextType},
    {XmlReader, "ReadToNextSibling", Sibling, BoolType, TextType},
    {XmlReader, "ReadToNextSibling", Sibling, BoolType, TextType, TextType},
    {XmlReader, "ReadInnerXml", Inner, TextType},
    {XmlReader, "ReadOuterXml", Outer, TextType},
    {XmlReader, "get_AttributeCount", AttributeCount, IntType},
    {XmlReader, "get_HasAttributes", HasAttributes, BoolType},
    {XmlReader, "get_HasValue", HasValue, BoolType},
    {XmlReader, "get_BaseURI", BaseUri, TextType},
    {XmlReader, "get_Depth", Depth, IntType},
    {XmlReader, "get_EOF", AtEnd, BoolType},
    {XmlReader, "get_IsDefault", IsDefault, BoolType},
    {XmlReader, "get_IsEmptyElement", IsEmpty, BoolType},
    {XmlReader, "get_LocalName", LocalName, TextType},
    {XmlReader, "get_Name", Qualified, TextType},
    {XmlReader, "get_NamespaceURI", Namespace, TextType},
    {XmlReader, "get_Prefix", Prefix, TextType},
    {XmlReader, "get_Value", Value, TextType},
    {XmlReader, "get_QuoteChar", Quote, CharType},
    {XmlReader, "get_XmlSpace", Space, SpaceEnum},
    {XmlReader, "get_XmlLang", Lang, TextType},
    {XmlReader, "get_NodeType", NodeType, NodeEnum},
    {XmlReader, "get_ReadState", State, StateEnum},
    {XmlReader, "get_NameTable", Table, XmlNameTable},
    {XmlReader, "get_Settings", Settings, Reader},
    {XmlReader, "get_CanReadBinaryContent", Binary, BoolType},
    {XmlReader, "get_CanReadValueChunk", ValueChunk, BoolType},
    {XmlReader, "get_CanResolveEntity", Resolve, BoolType},
};

bool part(Shape& raw, uint32_t tag, Type& value) {
    if (tag < xml_settings_count) return xml_tree::component(raw, tag, value);
    if (tag == VoidType) return raw.take({1});
    if (tag == Input) {
        value = io_record::reader;
        return raw.take({0x12}) && raw.runtime("TextReader", "System.IO");
    }
    if (tag == CharBuffer || tag == ByteBuffer) {
        value = {tag == CharBuffer ? Kind::CharArray : Kind::ByteArray};
        return tag == CharBuffer ? raw.take({0x1d, 3}) : raw.take({0x1d, 5});
    }
    if (tag == TextType) {
        value = {Kind::String};
        return raw.take({14});
    }
    value = {Kind::I32};
    if (tag == BoolType) return raw.take({2});
    if (tag == IntType) return raw.take({8});
    if (tag == CharType) return raw.take({3});
    uint32_t token = 0;
    if (!raw.take({0x11}) || !raw.type_ref(token)) return false;
    if (tag == ReaderEnum)
        return assembly_type_ref(raw.module(), token & 0xffffffu, "ReaderOptions", "System.Xml.Linq", document_scope);
    const auto type = tag == NodeEnum ? "XmlNodeType" : tag == StateEnum ? "ReadState" :
        tag == SpaceEnum ? "XmlSpace" : tag == DtdEnum ? "DtdProcessing" :
        tag == WhitespaceEnum ? "WhitespaceHandling" : "EntityHandling";
    return assembly_type_ref(raw.module(), token & 0xffffffu, type, "System.Xml", xml_scope);
}

bool bind_cursor(const BindingRequest& request, Type owner, Call& result) {
    for (const auto& item : api) {
        if (item.owner != owner.token || item.name != request.name) continue;
        auto raw = request.shape;
        Signature sig;
        sig.instance = item.op != Open;
        const uint8_t count = item.c != None ? 3 : item.b != None ? 2 : item.a != None ? 1 : 0;
        if (!raw.take({static_cast<uint8_t>(sig.instance ? 0x20 : 0), count}) ||
            !part(raw, item.result, sig.result)) continue;
        sig.parameters.resize(count);
        if ((count && !part(raw, item.a, sig.parameters[0])) ||
            (count > 1 && !part(raw, item.b, sig.parameters[1])) ||
            (count > 2 && !part(raw, item.c, sig.parameters[2])) || !raw.end()) continue;
        result = {std::move(sig), owner, request.token, Builtin::XmlSettings, item.op};
        return true;
    }
    if (owner.token != XmlReader) return false;
    const bool element = request.name.substr(0, 20) == "ReadElementContentAs";
    if (!element && request.name.substr(0, 13) != "ReadContentAs") return false;
    const auto suffix = request.name.substr(element ? 20 : 13);
    const uint8_t target = suffix == "Boolean" ? 2 : suffix == "Int" ? 8 : suffix == "Long" ? 10 :
                           suffix == "Float" ? 12 : suffix == "Double" ? 13 : suffix == "Decimal" ? decimal : 0;
    if (!target) return false;
    auto raw = request.shape;
    const bool named = element && raw.take({0x20, 2});
    if ((!named && !raw.take({0x20, 0})) || !consume(raw, target) || (named && !raw.take({14, 14})) ||
        !raw.end()) return false;
    Signature sig{project(target), {}, true};
    if (named) sig.parameters = {{Kind::String}, {Kind::String}};
    result = {std::move(sig), owner, request.token, Builtin::XmlSettings, (element ? NumericElement : Numeric) + target};
    return true;
}

}  // namespace xml_cursor
