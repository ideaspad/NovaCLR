// Only memory-backed TextWriter and StringBuilder targets are projected.
// URI, stream and file overloads are intentionally distinct MemberRefs.
namespace xml_output {
using namespace xml_settings;
enum Code : uint32_t {
    Ctor, Open, Finish, Flush, State, Settings, Lang, Space, Lookup,
    Document, EndDocument, StartElement, StartAttribute, EndAttribute, Attribute, Element,
    EndElement, FullEndElement, TextContent, Raw, White, CData, Comment, Instruction,
    NamedEntity, Character, Pair, Name, Token, QualifiedText, DocType,
    CharsContent, CharsRaw, BinHex, Base64, Format, Indentation, IndentChar, Quote, Namespaces,
    CopyAttributes, CopyNode, Scalar = 256, TreeWrite = 2048, TreeSave
};
enum Argument : uint32_t {
    None = 100, VoidType, BoolType, IntType, StringType, CharType, TextSink,
    BuilderSink, StateEnum, SpaceEnum, FormatEnum, CharBuffer, ByteBuffer
};
struct Member {
    uint32_t owner;
    std::string_view name;
    uint32_t code, result;
    uint32_t a = None, b = None, c = None, d = None;
};
constexpr Member members[] = {
    {XmlWriter, "Create", Open, XmlWriter, BuilderSink},
    {XmlWriter, "Create", Open, XmlWriter, BuilderSink, Writer},
    {XmlWriter, "Create", Open, XmlWriter, TextSink},
    {XmlWriter, "Create", Open, XmlWriter, TextSink, Writer},
    {XmlWriter, "Close", Finish, VoidType},
    {XmlWriter, "WriteAttributes", CopyAttributes, VoidType, XmlReader, BoolType},
    {XmlWriter, "WriteNode", CopyNode, VoidType, XmlReader, BoolType},
    {XNode, "WriteTo", TreeWrite, VoidType, XmlWriter},
    {XElement, "Save", TreeSave, VoidType, XmlWriter},
    {XDocument, "Save", TreeSave, VoidType, XmlWriter},
    {XmlWriter, "Dispose", Finish, VoidType},
    {XmlWriter, "Flush", Flush, VoidType},
    {XmlWriter, "get_WriteState", State, StateEnum},
    {XmlWriter, "get_Settings", Settings, Writer},
    {XmlWriter, "get_XmlLang", Lang, StringType},
    {XmlWriter, "get_XmlSpace", Space, SpaceEnum},
    {XmlWriter, "LookupPrefix", Lookup, StringType, StringType},
    {XmlWriter, "WriteStartDocument", Document, VoidType},
    {XmlWriter, "WriteStartDocument", Document, VoidType, BoolType},
    {XmlWriter, "WriteEndDocument", EndDocument, VoidType},
    {XmlWriter, "WriteStartElement", StartElement, VoidType, StringType},
    {XmlWriter, "WriteStartElement", StartElement, VoidType, StringType, StringType},
    {XmlWriter, "WriteStartElement", StartElement, VoidType, StringType, StringType, StringType},
    {XmlWriter, "WriteStartAttribute", StartAttribute, VoidType, StringType},
    {XmlWriter, "WriteStartAttribute", StartAttribute, VoidType, StringType, StringType},
    {XmlWriter, "WriteStartAttribute", StartAttribute, VoidType, StringType, StringType, StringType},
    {XmlWriter, "WriteEndAttribute", EndAttribute, VoidType},
    {XmlWriter, "WriteAttributeString", Attribute, VoidType, StringType, StringType},
    {XmlWriter, "WriteAttributeString", Attribute, VoidType, StringType, StringType, StringType},
    {XmlWriter, "WriteAttributeString", Attribute, VoidType, StringType, StringType, StringType, StringType},
    {XmlWriter, "WriteElementString", Element, VoidType, StringType, StringType},
    {XmlWriter, "WriteElementString", Element, VoidType, StringType, StringType, StringType},
    {XmlWriter, "WriteElementString", Element, VoidType, StringType, StringType, StringType, StringType},
    {XmlWriter, "WriteEndElement", EndElement, VoidType},
    {XmlWriter, "WriteFullEndElement", FullEndElement, VoidType},
    {XmlWriter, "WriteString", TextContent, VoidType, StringType},
    {XmlWriter, "WriteValue", TextContent, VoidType, StringType},
    {XmlWriter, "WriteRaw", Raw, VoidType, StringType},
    {XmlWriter, "WriteWhitespace", White, VoidType, StringType},
    {XmlWriter, "WriteCData", CData, VoidType, StringType},
    {XmlWriter, "WriteComment", Comment, VoidType, StringType},
    {XmlWriter, "WriteProcessingInstruction", Instruction, VoidType, StringType, StringType},
    {XmlWriter, "WriteEntityRef", NamedEntity, VoidType, StringType},
    {XmlWriter, "WriteCharEntity", Character, VoidType, CharType},
    {XmlWriter, "WriteSurrogateCharEntity", Pair, VoidType, CharType, CharType},
    {XmlWriter, "WriteName", Name, VoidType, StringType},
    {XmlWriter, "WriteNmToken", Token, VoidType, StringType},
    {XmlWriter, "WriteQualifiedName", QualifiedText, VoidType, StringType, StringType},
    {XmlWriter, "WriteDocType", DocType, VoidType, StringType, StringType, StringType, StringType},
    {XmlWriter, "WriteChars", CharsContent, VoidType, CharBuffer, IntType, IntType},
    {XmlWriter, "WriteRaw", CharsRaw, VoidType, CharBuffer, IntType, IntType},
    {XmlWriter, "WriteBinHex", BinHex, VoidType, ByteBuffer, IntType, IntType},
    {XmlWriter, "WriteBase64", Base64, VoidType, ByteBuffer, IntType, IntType},
    {XmlTextWriter, ".ctor", Ctor, VoidType, TextSink},
    {XmlTextWriter, "get_Formatting", Format, FormatEnum},
    {XmlTextWriter, "set_Formatting", Format, VoidType, FormatEnum},
    {XmlTextWriter, "get_Indentation", Indentation, IntType},
    {XmlTextWriter, "set_Indentation", Indentation, VoidType, IntType},
    {XmlTextWriter, "get_IndentChar", IndentChar, CharType},
    {XmlTextWriter, "set_IndentChar", IndentChar, VoidType, CharType},
    {XmlTextWriter, "get_QuoteChar", Quote, CharType},
    {XmlTextWriter, "set_QuoteChar", Quote, VoidType, CharType},
    {XmlTextWriter, "get_Namespaces", Namespaces, BoolType},
    {XmlTextWriter, "set_Namespaces", Namespaces, VoidType, BoolType},
};

bool consume_part(Shape& raw, uint32_t kind, Type& type) {
    if (kind < xml_settings_count) return xml_tree::component(raw, kind, type);
    if (kind == VoidType) return raw.take({1});
    if (kind == TextSink) {
        type = io_record::writer;
        return raw.take({0x12}) && raw.runtime("TextWriter", "System.IO");
    }
    if (kind == BuilderSink) {
        type = {Kind::Builder};
        return raw.take({0x12}) && raw.runtime("StringBuilder", "System.Text");
    }
    if (kind == ByteBuffer || kind == CharBuffer) {
        type = {kind == ByteBuffer ? Kind::ByteArray : Kind::CharArray};
        return kind == ByteBuffer ? raw.take({0x1d, 5}) : raw.take({0x1d, 3});
    }
    if (kind == StringType) {
        type = {Kind::String};
        return raw.take({14});
    }
    type = {Kind::I32};
    if (kind == BoolType) return raw.take({2});
    if (kind == IntType) return raw.take({8});
    if (kind == CharType) return raw.take({3});
    const auto name = kind == SpaceEnum ? "XmlSpace" : kind == StateEnum ? "WriteState" : "Formatting";
    uint32_t token = 0;
    return raw.take({0x11}) && raw.type_ref(token) &&
           assembly_type_ref(raw.module(), token & 0xffffffu, name, "System.Xml", xml_scope);
}

bool bind_writer(const BindingRequest& request, Type owner, Call& result) {
    for (const auto& item : members) {
        if (item.owner != owner.token || item.name != request.name) continue;
        auto raw = request.shape;
        Signature sig;
        sig.instance = item.code != Open;
        const uint8_t count = item.d != None ? 4 : item.c != None ? 3 : item.b != None ? 2 : item.a != None ? 1 : 0;
        if (!raw.take({static_cast<uint8_t>(sig.instance ? 0x20 : 0), count}) ||
            !consume_part(raw, item.result, sig.result)) continue;
        sig.parameters.resize(count);
        if ((count && !consume_part(raw, item.a, sig.parameters[0])) ||
            (count > 1 && !consume_part(raw, item.b, sig.parameters[1])) ||
            (count > 2 && !consume_part(raw, item.c, sig.parameters[2])) ||
            (count > 3 && !consume_part(raw, item.d, sig.parameters[3])) || !raw.end()) continue;
        result = {std::move(sig), owner, request.token, Builtin::XmlSettings, item.code};
        return true;
    }
    if (owner.token == XmlWriter && request.name == "WriteValue") {
        for (const uint8_t tag : std::array<uint8_t, 6>{2, 8, 10, 12, 13, decimal}) {
            auto raw = request.shape;
            if (!raw.take({0x20, 1, 1}) || !consume(raw, tag) || !raw.end()) continue;
            result = {{{}, {project(tag)}, true}, owner, request.token, Builtin::XmlSettings, Scalar + tag};
            return true;
        }
    }
    return false;
}
}  // namespace xml_output
