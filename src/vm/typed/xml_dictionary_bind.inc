// Bind dictionary names and ordinary strings separately. A stream is limited
// to the VM's own memory stream projection by the declared parameter type.
namespace xml_dictionary {
using namespace xml_settings;
using xml_cursor::None;
using xml_cursor::IntType;
using xml_cursor::TextType;
using xml_cursor::BoolType;
using xml_cursor::VoidType;
using xml_cursor::ByteBuffer;
using xml_cursor::CharBuffer;

enum class Op : uint32_t {
    Ctor, ReadStream = 8192, WriteStream,
    WrapReader, BytesInput, BytesSlice, TextInput, Limits, Canonical, AttributeValue, Local, Uri,
    AtStart, Lookup, Start, ContentChars, ValueBytes, Element64, ElementHex, Content64, ContentHex,
    ContentGuid, ElementGuid, GuidValue,
    ContentDuration, ElementDuration, WrapWriter, TextOutput, StringValue, DurationValue, StartField,
    StartElement, Element, Field, CopyNode, QualifiedName, XmlField, XmlnsField, Require, Full,
    Return32, Read32, Write32, Return64, Read64, Write64,
};
enum Special : uint32_t { Stream = 160, Options, Encoding, Duration, I32Array, I64Array, Strings, GuidType };
struct Api {
    uint32_t owner;
    std::string_view name;
    Op op;
    uint32_t result;
    uint32_t args[6];
};
constexpr Api api[] = {
    {DictionaryReader, "CreateDictionaryReader", Op::WrapReader, DictionaryReader, {XmlReader}},
    {DictionaryReader, "CreateTextReader", Op::BytesInput, DictionaryReader, {ByteBuffer, Quotas}},
    {DictionaryReader, "CreateTextReader", Op::BytesSlice, DictionaryReader,
        {ByteBuffer, IntType, IntType, Quotas}},
    {DictionaryReader, "CreateTextReader", Op::TextInput, DictionaryReader, {Stream, Quotas}},
    {DictionaryReader, "get_Quotas", Op::Limits, Quotas, {}},
    {DictionaryReader, "get_CanCanonicalize", Op::Canonical, BoolType, {}},
    {DictionaryReader, "GetAttribute", Op::AttributeValue, TextType, {DictionaryString, DictionaryString}},
    {DictionaryReader, "IsLocalName", Op::Local, BoolType, {TextType}},
    {DictionaryReader, "IsLocalName", Op::Local, BoolType, {DictionaryString}},
    {DictionaryReader, "IsNamespaceUri", Op::Uri, BoolType, {TextType}},
    {DictionaryReader, "IsNamespaceUri", Op::Uri, BoolType, {DictionaryString}},
    {DictionaryReader, "IsStartElement", Op::AtStart, BoolType, {DictionaryString, DictionaryString}},
    {DictionaryReader, "IndexOfLocalName", Op::Lookup, IntType, {Strings, TextType}},
    {DictionaryReader, "ReadStartElement", Op::Start, VoidType, {DictionaryString, DictionaryString}},
    {DictionaryReader, "ReadContentAsChars", Op::ContentChars, IntType, {CharBuffer, IntType, IntType}},
    {DictionaryReader, "ReadValueAsBase64", Op::ValueBytes, IntType, {ByteBuffer, IntType, IntType}},
    {DictionaryReader, "ReadElementContentAsBase64", Op::Element64, ByteBuffer, {}},
    {DictionaryReader, "ReadElementContentAsBinHex", Op::ElementHex, ByteBuffer, {}},
    {DictionaryReader, "ReadContentAsBase64", Op::Content64, ByteBuffer, {}},
    {DictionaryReader, "ReadContentAsBinHex", Op::ContentHex, ByteBuffer, {}},
    {DictionaryReader, "ReadContentAsGuid", Op::ContentGuid, GuidType, {}},
    {DictionaryReader, "ReadElementContentAsGuid", Op::ElementGuid, GuidType, {}},
    {DictionaryReader, "ReadContentAsTimeSpan", Op::ContentDuration, Duration, {}},
    {DictionaryReader, "ReadElementContentAsTimeSpan", Op::ElementDuration, Duration, {}},
    {DictionaryWriter, "CreateDictionaryWriter", Op::WrapWriter, DictionaryWriter, {XmlWriter}},
    {DictionaryWriter, "CreateTextWriter", Op::TextOutput, DictionaryWriter, {Stream}},
    {DictionaryWriter, "CreateTextWriter", Op::TextOutput, DictionaryWriter, {Stream, Encoding}},
    {DictionaryWriter, "CreateTextWriter", Op::TextOutput, DictionaryWriter, {Stream, Encoding, BoolType}},
    {DictionaryWriter, "get_CanCanonicalize", Op::Canonical, BoolType, {}},
    {DictionaryWriter, "WriteString", Op::StringValue, VoidType, {DictionaryString}},
    {DictionaryWriter, "WriteValue", Op::StringValue, VoidType, {DictionaryString}},
    {DictionaryWriter, "WriteValue", Op::GuidValue, VoidType, {GuidType}},
    {DictionaryWriter, "WriteValue", Op::DurationValue, VoidType, {Duration}},
    {DictionaryWriter, "WriteStartAttribute", Op::StartField, VoidType, {DictionaryString, DictionaryString}},
    {DictionaryWriter, "WriteStartAttribute", Op::StartField, VoidType,
        {TextType, DictionaryString, DictionaryString}},
    {DictionaryWriter, "WriteStartElement", Op::StartElement, VoidType, {DictionaryString, DictionaryString}},
    {DictionaryWriter, "WriteStartElement", Op::StartElement, VoidType,
        {TextType, DictionaryString, DictionaryString}},
    {DictionaryWriter, "WriteElementString", Op::Element, VoidType, {DictionaryString, DictionaryString, TextType}},
    {DictionaryWriter, "WriteElementString", Op::Element, VoidType,
        {TextType, DictionaryString, DictionaryString, TextType}},
    {DictionaryWriter, "WriteAttributeString", Op::Field, VoidType, {DictionaryString, DictionaryString, TextType}},
    {DictionaryWriter, "WriteAttributeString", Op::Field, VoidType,
        {TextType, DictionaryString, DictionaryString, TextType}},
    {DictionaryWriter, "WriteNode", Op::CopyNode, VoidType, {DictionaryReader, BoolType}},
    {DictionaryWriter, "WriteNode", Op::CopyNode, VoidType, {XmlReader, BoolType}},
    {DictionaryWriter, "WriteQualifiedName", Op::QualifiedName, VoidType, {DictionaryString, DictionaryString}},
    {DictionaryWriter, "WriteXmlAttribute", Op::XmlField, VoidType, {TextType, TextType}},
    {DictionaryWriter, "WriteXmlAttribute", Op::XmlField, VoidType, {DictionaryString, DictionaryString}},
    {DictionaryWriter, "WriteXmlnsAttribute", Op::XmlnsField, VoidType, {TextType, TextType}},
    {DictionaryWriter, "WriteXmlnsAttribute", Op::XmlnsField, VoidType, {TextType, DictionaryString}},
    {XmlReader, "Create", Op::ReadStream, XmlReader, {Stream}},
    {XmlReader, "Create", Op::ReadStream, XmlReader, {Stream, Options}},
    {XmlReader, "Create", Op::ReadStream, XmlReader, {Stream, Options, TextType}},
    {XmlWriter, "Create", Op::WriteStream, XmlWriter, {Stream}},
    {XmlWriter, "Create", Op::WriteStream, XmlWriter, {Stream, Writer}},
    {XmlTextReader, ".ctor", Op::Ctor, VoidType, {Stream}},
    {XmlTextReader, ".ctor", Op::Ctor, VoidType, {Stream, XmlNameTable}},
    {XmlTextReader, ".ctor", Op::Ctor, VoidType, {TextType, Stream}},
    {XmlTextReader, ".ctor", Op::Ctor, VoidType, {TextType, Stream, XmlNameTable}},
    {XmlTextWriter, ".ctor", Op::Ctor, VoidType, {Stream, Encoding}},
    {DictionaryReader, "MoveToStartElement", Op::Require, VoidType, {}},
    {DictionaryReader, "MoveToStartElement", Op::Require, VoidType, {TextType}},
    {DictionaryReader, "MoveToStartElement", Op::Require, VoidType, {TextType, TextType}},
    {DictionaryReader, "MoveToStartElement", Op::Require, VoidType, {DictionaryString, DictionaryString}},
    {DictionaryReader, "ReadFullStartElement", Op::Full, VoidType, {}},
    {DictionaryReader, "ReadFullStartElement", Op::Full, VoidType, {TextType}},
    {DictionaryReader, "ReadFullStartElement", Op::Full, VoidType, {TextType, TextType}},
    {DictionaryReader, "ReadFullStartElement", Op::Full, VoidType, {DictionaryString, DictionaryString}},
    {DictionaryReader, "ReadInt32Array", Op::Return32, I32Array, {TextType, TextType}},
    {DictionaryReader, "ReadArray", Op::Read32, IntType, {TextType, TextType, I32Array, IntType, IntType}},
    {DictionaryWriter, "WriteArray", Op::Write32, VoidType,
        {TextType, TextType, TextType, I32Array, IntType, IntType}},
    {DictionaryReader, "ReadInt64Array", Op::Return64, I64Array, {TextType, TextType}},
    {DictionaryReader, "ReadArray", Op::Read64, IntType, {TextType, TextType, I64Array, IntType, IntType}},
    {DictionaryWriter, "WriteArray", Op::Write64, VoidType,
        {TextType, TextType, TextType, I64Array, IntType, IntType}},
    {DictionaryReader, "ReadInt32Array", Op::Return32, I32Array, {DictionaryString, DictionaryString}},
    {DictionaryReader, "ReadArray", Op::Read32, IntType,
        {DictionaryString, DictionaryString, I32Array, IntType, IntType}},
    {DictionaryWriter, "WriteArray", Op::Write32, VoidType,
        {TextType, DictionaryString, DictionaryString, I32Array, IntType, IntType}},
    {DictionaryReader, "ReadInt64Array", Op::Return64, I64Array, {DictionaryString, DictionaryString}},
    {DictionaryReader, "ReadArray", Op::Read64, IntType,
        {DictionaryString, DictionaryString, I64Array, IntType, IntType}},
    {DictionaryWriter, "WriteArray", Op::Write64, VoidType,
        {TextType, DictionaryString, DictionaryString, I64Array, IntType, IntType}},
};
bool part(Shape& raw, uint32_t kind, Type& type) {
    switch (kind) {
    case Options: return xml_cursor::part(raw, Reader, type);
    case Stream:
        type = io_record::stream_type;
        return raw.take({0x12}) && raw.runtime("Stream", "System.IO");
    case Encoding:
        type = {Kind::Encoding};
        return raw.take({0x12}) && raw.runtime("Encoding", "System.Text");
    case GuidType:
        type = {Kind::GuidValue};
        return raw.take({0x11}) && raw.runtime("Guid");
    case Duration:
        type = {Kind::TimeSpan};
        return consume(raw, duration);
    case Strings:
        type = {Kind::StringArray};
        return raw.take({0x1d, 14});
    case I32Array: case I64Array:
        type = {kind == I32Array ? Kind::Array : Kind::LongArray};
        return raw.take({0x1d, static_cast<uint8_t>(kind == I32Array ? 8 : 10)});
    default: return xml_cursor::part(raw, kind, type);
    }
}
bool stream_call(const Call& call) {
    const auto op = static_cast<Op>(call.id);
    if (op == Op::ReadStream || op == Op::WriteStream) return true;
    if (op != Op::Ctor || (call.owner.token != XmlTextWriter && call.owner.token != XmlTextReader)) return false;
    const auto& args = call.signature.parameters;
    return std::find(args.begin(), args.end(), io_record::stream_type) != args.end();
}
bool bind(const BindingRequest& request, Type owner, Call& result) {
    for (const auto& item : api) {
        if (item.owner != owner.token || item.name != request.name) continue;
        Signature sig;
        sig.instance = request.name.substr(0, 6) != "Create";
        auto raw = request.shape;
        uint8_t count = 0;
        while (count < 6 && item.args[count]) ++count;
        if (!raw.take({static_cast<uint8_t>(sig.instance ? 0x20 : 0), count}) ||
            !part(raw, item.result, sig.result)) continue;
        sig.parameters.resize(count);
        bool matches = true;
        for (size_t i = 0; i < count; ++i) {
            if (!part(raw, item.args[i], sig.parameters[i])) { matches = false; break; }
        }
        if (!matches || !raw.end()) continue;
        result = {std::move(sig), owner, request.token, Builtin::XmlSettings, static_cast<uint32_t>(item.op)};
        return true;
    }
    if (owner.token == DictionaryReader)
        return xml_cursor::bind_cursor(request, {Kind::XmlSettings, XmlReader}, result);
    if (owner.token == DictionaryWriter)
        return xml_output::bind_writer(request, {Kind::XmlSettings, XmlWriter}, result);
    return false;
}
}  // namespace xml_dictionary
