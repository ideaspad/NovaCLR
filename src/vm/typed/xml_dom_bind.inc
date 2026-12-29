// Exact XML DOM references. A node keeps its public type when passed
// through a base XmlNode or XmlCharacterData member.
namespace xml_dom {
using namespace xml_settings;
using xml_cursor::BoolType;
using xml_cursor::IntType;
using xml_cursor::TextType;
using xml_cursor::VoidType;
using xml_cursor::Input;
using xml_cursor::NodeEnum;
using xml_cursor::None;

enum class Op : uint32_t {
    Ctor, Navigator, Write, WriteContents, AppendChild, Clone, CloneNode,
    GetNamespaceOfPrefix, GetPrefixOfNamespace, InsertAfter,
    InsertBefore, Normalize, PrependChild, RemoveAll, RemoveChild, ReplaceChild, SelectNodes,
    SelectSingleNode, Supports, GetAttributes, GetBaseURI, GetChildNodes, GetFirstChild, GetHasChildNodes,
    GetInnerText, SetInnerText, GetInnerXml, SetInnerXml, GetIsReadOnly, GetItem, GetLastChild, GetLocalName,
    GetName, GetNamespaceURI, GetNextSibling, GetNodeType, GetOuterXml, GetOwnerDocument, GetParentNode,
    GetPrefix, SetPrefix, GetPreviousSibling, GetPreviousText, GetValue, SetValue, AppendData, DeleteData,
    InsertData, ReplaceData, Substring, GetData, SetData, GetLength, CreateAttribute, CreateCDataSection,
    CreateComment, CreateDocumentFragment, CreateElement, CreateProcessingInstruction,
    CreateSignificantWhitespace, CreateTextNode, CreateWhitespace, CreateXmlDeclaration, GetElementsByTagName,
    ImportNode, Load, LoadXml, GetDocumentElement, GetImplementation, GetNameTable, GetPreserveWhitespace,
    SetPreserveWhitespace, GetAttribute, GetAttributeNode, HasAttribute, RemoveAllAttributes, RemoveAttribute,
    RemoveAttributeAt, RemoveAttributeNode, SetAttribute, SetAttributeNode, GetHasAttributes, GetIsEmpty,
    SetIsEmpty, GetOwnerElement, GetSpecified, SplitText, GetTarget, GetEncoding, SetEncoding, GetStandalone,
    SetStandalone, GetVersion, Append, Prepend, Remove, RemoveAt, SetNamedItem, GetItemOf, GetNamedItem, Item,
    RemoveNamedItem, GetCount, CreateDocument, HasFeature, CreateNode, LoadReader, ReadNode, Save,
};
struct Api {
    uint32_t owner;
    std::string_view name;
    Op op;
    uint32_t result, a = None, b = None, c = None, d = None;
};
constexpr Api api[] = {
    {DomDocument, "CreateNode", Op::CreateNode, DomNode, TextType, TextType, TextType},
    {DomDocument, "CreateNode", Op::CreateNode, DomNode, NodeEnum, TextType, TextType},
    {DomDocument, "CreateNode", Op::CreateNode, DomNode, NodeEnum, TextType, TextType, TextType},
    {DomDocument, "ReadNode", Op::ReadNode, DomNode, XmlReader},
    {DomDocument, "Load", Op::LoadReader, VoidType, XmlReader},
    {DomDocument, "Save", Op::Save, VoidType, XmlWriter},
    {DomNodeReader, ".ctor", Op::Ctor, VoidType, DomNode},
    {DomNode, "CreateNavigator", Op::Navigator, XPathNavigator},
    {DomNode, "WriteTo", Op::Write, VoidType, XmlWriter},
    {DomNode, "WriteContentTo", Op::WriteContents, VoidType, XmlWriter},
    {DomNode, "AppendChild", Op::AppendChild, DomNode, DomNode},
    {DomNode, "Clone", Op::Clone, DomNode},
    {DomNode, "CloneNode", Op::CloneNode, DomNode, BoolType},
    {DomNode, "GetNamespaceOfPrefix", Op::GetNamespaceOfPrefix, TextType, TextType},
    {DomNode, "GetPrefixOfNamespace", Op::GetPrefixOfNamespace, TextType, TextType},
    {DomNode, "InsertAfter", Op::InsertAfter, DomNode, DomNode, DomNode},
    {DomNode, "InsertBefore", Op::InsertBefore, DomNode, DomNode, DomNode},
    {DomNode, "Normalize", Op::Normalize, VoidType},
    {DomNode, "PrependChild", Op::PrependChild, DomNode, DomNode},
    {DomNode, "RemoveAll", Op::RemoveAll, VoidType},
    {DomNode, "RemoveChild", Op::RemoveChild, DomNode, DomNode},
    {DomNode, "ReplaceChild", Op::ReplaceChild, DomNode, DomNode, DomNode},
    {DomNode, "SelectNodes", Op::SelectNodes, DomNodeList, TextType},
    {DomNode, "SelectNodes", Op::SelectNodes, DomNodeList, TextType, XmlNamespaceManager},
    {DomNode, "SelectSingleNode", Op::SelectSingleNode, DomNode, TextType},
    {DomNode, "SelectSingleNode", Op::SelectSingleNode, DomNode, TextType, XmlNamespaceManager},
    {DomNode, "Supports", Op::Supports, BoolType, TextType, TextType},
    {DomNode, "get_Attributes", Op::GetAttributes, DomAttributeCollection},
    {DomNode, "get_BaseURI", Op::GetBaseURI, TextType},
    {DomNode, "get_ChildNodes", Op::GetChildNodes, DomNodeList},
    {DomNode, "get_FirstChild", Op::GetFirstChild, DomNode},
    {DomNode, "get_HasChildNodes", Op::GetHasChildNodes, BoolType},
    {DomNode, "get_InnerText", Op::GetInnerText, TextType},
    {DomNode, "set_InnerText", Op::SetInnerText, VoidType, TextType},
    {DomNode, "get_InnerXml", Op::GetInnerXml, TextType},
    {DomNode, "set_InnerXml", Op::SetInnerXml, VoidType, TextType},
    {DomNode, "get_IsReadOnly", Op::GetIsReadOnly, BoolType},
    {DomNode, "get_Item", Op::GetItem, DomElement, TextType},
    {DomNode, "get_Item", Op::GetItem, DomElement, TextType, TextType},
    {DomNode, "get_LastChild", Op::GetLastChild, DomNode},
    {DomNode, "get_LocalName", Op::GetLocalName, TextType},
    {DomNode, "get_Name", Op::GetName, TextType},
    {DomNode, "get_NamespaceURI", Op::GetNamespaceURI, TextType},
    {DomNode, "get_NextSibling", Op::GetNextSibling, DomNode},
    {DomNode, "get_NodeType", Op::GetNodeType, NodeEnum},
    {DomNode, "get_OuterXml", Op::GetOuterXml, TextType},
    {DomNode, "get_OwnerDocument", Op::GetOwnerDocument, DomDocument},
    {DomNode, "get_ParentNode", Op::GetParentNode, DomNode},
    {DomNode, "get_Prefix", Op::GetPrefix, TextType},
    {DomNode, "set_Prefix", Op::SetPrefix, VoidType, TextType},
    {DomNode, "get_PreviousSibling", Op::GetPreviousSibling, DomNode},
    {DomNode, "get_PreviousText", Op::GetPreviousText, DomNode},
    {DomNode, "get_Value", Op::GetValue, TextType},
    {DomNode, "set_Value", Op::SetValue, VoidType, TextType},
    {DomCharacterData, "AppendData", Op::AppendData, VoidType, TextType},
    {DomCharacterData, "DeleteData", Op::DeleteData, VoidType, IntType, IntType},
    {DomCharacterData, "InsertData", Op::InsertData, VoidType, IntType, TextType},
    {DomCharacterData, "ReplaceData", Op::ReplaceData, VoidType, IntType, IntType, TextType},
    {DomCharacterData, "Substring", Op::Substring, TextType, IntType, IntType},
    {DomCharacterData, "get_Data", Op::GetData, TextType},
    {DomCharacterData, "set_Data", Op::SetData, VoidType, TextType},
    {DomCharacterData, "get_Length", Op::GetLength, IntType},
    {DomDocument, ".ctor", Op::Ctor, VoidType},
    {DomDocument, ".ctor", Op::Ctor, VoidType, XmlNameTable},
    {DomDocument, "CreateAttribute", Op::CreateAttribute, DomAttribute, TextType},
    {DomDocument, "CreateAttribute", Op::CreateAttribute, DomAttribute, TextType, TextType},
    {DomDocument, "CreateAttribute", Op::CreateAttribute, DomAttribute, TextType, TextType, TextType},
    {DomDocument, "CreateCDataSection", Op::CreateCDataSection, DomCDataSection, TextType},
    {DomDocument, "CreateComment", Op::CreateComment, DomComment, TextType},
    {DomDocument, "CreateDocumentFragment", Op::CreateDocumentFragment, DomDocumentFragment},
    {DomDocument, "CreateElement", Op::CreateElement, DomElement, TextType},
    {DomDocument, "CreateElement", Op::CreateElement, DomElement, TextType, TextType},
    {DomDocument, "CreateElement", Op::CreateElement, DomElement, TextType, TextType, TextType},
    {DomDocument, "CreateProcessingInstruction", Op::CreateProcessingInstruction,
     DomProcessingInstruction, TextType, TextType},
    {DomDocument, "CreateSignificantWhitespace", Op::CreateSignificantWhitespace, DomSignificantWhitespace, TextType},
    {DomDocument, "CreateTextNode", Op::CreateTextNode, DomText, TextType},
    {DomDocument, "CreateWhitespace", Op::CreateWhitespace, DomWhitespace, TextType},
    {DomDocument, "CreateXmlDeclaration", Op::CreateXmlDeclaration, DomDeclaration, TextType, TextType, TextType},
    {DomDocument, "GetElementsByTagName", Op::GetElementsByTagName, DomNodeList, TextType},
    {DomDocument, "GetElementsByTagName", Op::GetElementsByTagName, DomNodeList, TextType, TextType},
    {DomDocument, "ImportNode", Op::ImportNode, DomNode, DomNode, BoolType},
    {DomDocument, "Load", Op::Load, VoidType, Input},
    {DomDocument, "LoadXml", Op::LoadXml, VoidType, TextType},
    {DomDocument, "get_DocumentElement", Op::GetDocumentElement, DomElement},
    {DomDocument, "get_Implementation", Op::GetImplementation, DomImplementation},
    {DomDocument, "get_NameTable", Op::GetNameTable, XmlNameTable},
    {DomDocument, "get_PreserveWhitespace", Op::GetPreserveWhitespace, BoolType},
    {DomDocument, "set_PreserveWhitespace", Op::SetPreserveWhitespace, VoidType, BoolType},
    {DomElement, "GetAttribute", Op::GetAttribute, TextType, TextType},
    {DomElement, "GetAttribute", Op::GetAttribute, TextType, TextType, TextType},
    {DomElement, "GetAttributeNode", Op::GetAttributeNode, DomAttribute, TextType},
    {DomElement, "GetAttributeNode", Op::GetAttributeNode, DomAttribute, TextType, TextType},
    {DomElement, "GetElementsByTagName", Op::GetElementsByTagName, DomNodeList, TextType},
    {DomElement, "GetElementsByTagName", Op::GetElementsByTagName, DomNodeList, TextType, TextType},
    {DomElement, "HasAttribute", Op::HasAttribute, BoolType, TextType},
    {DomElement, "HasAttribute", Op::HasAttribute, BoolType, TextType, TextType},
    {DomElement, "RemoveAllAttributes", Op::RemoveAllAttributes, VoidType},
    {DomElement, "RemoveAttribute", Op::RemoveAttribute, VoidType, TextType},
    {DomElement, "RemoveAttribute", Op::RemoveAttribute, VoidType, TextType, TextType},
    {DomElement, "RemoveAttributeAt", Op::RemoveAttributeAt, DomNode, IntType},
    {DomElement, "RemoveAttributeNode", Op::RemoveAttributeNode, DomAttribute, DomAttribute},
    {DomElement, "RemoveAttributeNode", Op::RemoveAttributeNode, DomAttribute, TextType, TextType},
    {DomElement, "SetAttribute", Op::SetAttribute, VoidType, TextType, TextType},
    {DomElement, "SetAttribute", Op::SetAttribute, TextType, TextType, TextType, TextType},
    {DomElement, "SetAttributeNode", Op::SetAttributeNode, DomAttribute, DomAttribute},
    {DomElement, "SetAttributeNode", Op::SetAttributeNode, DomAttribute, TextType, TextType},
    {DomElement, "get_HasAttributes", Op::GetHasAttributes, BoolType},
    {DomElement, "get_IsEmpty", Op::GetIsEmpty, BoolType},
    {DomElement, "set_IsEmpty", Op::SetIsEmpty, VoidType, BoolType},
    {DomAttribute, "get_OwnerElement", Op::GetOwnerElement, DomElement},
    {DomAttribute, "get_Specified", Op::GetSpecified, BoolType},
    {DomText, "SplitText", Op::SplitText, DomText, IntType},
    {DomProcessingInstruction, "get_Data", Op::GetData, TextType},
    {DomProcessingInstruction, "set_Data", Op::SetData, VoidType, TextType},
    {DomProcessingInstruction, "get_Target", Op::GetTarget, TextType},
    {DomDeclaration, "get_Encoding", Op::GetEncoding, TextType},
    {DomDeclaration, "set_Encoding", Op::SetEncoding, VoidType, TextType},
    {DomDeclaration, "get_Standalone", Op::GetStandalone, TextType},
    {DomDeclaration, "set_Standalone", Op::SetStandalone, VoidType, TextType},
    {DomDeclaration, "get_Version", Op::GetVersion, TextType},
    {DomAttributeCollection, "Append", Op::Append, DomAttribute, DomAttribute},
    {DomAttributeCollection, "InsertAfter", Op::InsertAfter, DomAttribute, DomAttribute, DomAttribute},
    {DomAttributeCollection, "InsertBefore", Op::InsertBefore, DomAttribute, DomAttribute, DomAttribute},
    {DomAttributeCollection, "Prepend", Op::Prepend, DomAttribute, DomAttribute},
    {DomAttributeCollection, "Remove", Op::Remove, DomAttribute, DomAttribute},
    {DomAttributeCollection, "RemoveAll", Op::RemoveAll, VoidType},
    {DomAttributeCollection, "RemoveAt", Op::RemoveAt, DomAttribute, IntType},
    {DomAttributeCollection, "SetNamedItem", Op::SetNamedItem, DomNode, DomNode},
    {DomAttributeCollection, "get_ItemOf", Op::GetItemOf, DomAttribute, IntType},
    {DomAttributeCollection, "get_ItemOf", Op::GetItemOf, DomAttribute, TextType},
    {DomAttributeCollection, "get_ItemOf", Op::GetItemOf, DomAttribute, TextType, TextType},
    {DomNamedNodeMap, "GetNamedItem", Op::GetNamedItem, DomNode, TextType},
    {DomNamedNodeMap, "GetNamedItem", Op::GetNamedItem, DomNode, TextType, TextType},
    {DomNamedNodeMap, "Item", Op::Item, DomNode, IntType},
    {DomNamedNodeMap, "RemoveNamedItem", Op::RemoveNamedItem, DomNode, TextType},
    {DomNamedNodeMap, "RemoveNamedItem", Op::RemoveNamedItem, DomNode, TextType, TextType},
    {DomNamedNodeMap, "SetNamedItem", Op::SetNamedItem, DomNode, DomNode},
    {DomNamedNodeMap, "get_Count", Op::GetCount, IntType},
    {DomNodeList, "Item", Op::Item, DomNode, IntType},
    {DomNodeList, "get_Count", Op::GetCount, IntType},
    {DomNodeList, "get_ItemOf", Op::GetItemOf, DomNode, IntType},
    {DomImplementation, ".ctor", Op::Ctor, VoidType},
    {DomImplementation, ".ctor", Op::Ctor, VoidType, XmlNameTable},
    {DomImplementation, "CreateDocument", Op::CreateDocument, DomDocument},
    {DomImplementation, "HasFeature", Op::HasFeature, BoolType, TextType, TextType},
};

bool assignable(uint32_t expected, uint32_t actual) {
    if (expected == DomNode)
        return (actual >= DomDocument && actual <= DomDocumentFragment) || actual == DomLinkedNode;
    if (expected == DomLinkedNode)
        return actual == DomElement || (actual >= DomCharacterData && actual <= DomDeclaration);
    if (expected == DomCharacterData) return actual >= DomText && actual <= DomSignificantWhitespace;
    return expected == DomNamedNodeMap && actual == DomAttributeCollection;
}
bool bind(const BindingRequest& request, Type owner, Call& result) {
    for (const auto& item : api) {
        if (item.name != request.name || (item.owner != owner.token && !assignable(item.owner, owner.token)))
            continue;
        Signature sig;
        sig.instance = true;
        const uint8_t count = item.d != None ? 4 : item.c != None ? 3 : item.b != None ? 2 : item.a != None ? 1 : 0;
        auto raw = request.shape;
        if (!raw.take({0x20, count}) || !xml_cursor::part(raw, item.result, sig.result)) continue;
        sig.parameters.resize(count);
        if ((count && !xml_cursor::part(raw, item.a, sig.parameters[0])) ||
            (count > 1 && !xml_cursor::part(raw, item.b, sig.parameters[1])) ||
            (count > 2 && !xml_cursor::part(raw, item.c, sig.parameters[2])) ||
            (count > 3 && !xml_cursor::part(raw, item.d, sig.parameters[3])) || !raw.end()) continue;
        result = {std::move(sig), owner, request.token, Builtin::XmlSettings, static_cast<uint32_t>(item.op)};
        return true;
    }
    return false;
}
}  // namespace xml_dom
