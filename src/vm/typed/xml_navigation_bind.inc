// XPathDocument lives in System.Xml.XPath, whereas the navigator and iterator
// contracts live in System.Xml.ReaderWriter. Resolve each reference by scope.
namespace xml_navigation {
using namespace xml_settings;
using xml_cursor::BoolType;
using xml_cursor::IntType;
using xml_cursor::TextType;
using xml_cursor::VoidType;
using xml_cursor::Input;
using xml_cursor::SpaceEnum;
using xml_cursor::None;

enum class Op : uint32_t {
    Construct, NewCursor, FromNode, WrapNode, SelectElement, Copy, Advance, Length, Position,
    CurrentItem, Compile, Source, Result, SetContext, IsNode, Value, Boolean, Long, Integer,
    Double, BaseUri, CanEdit, HasAttributes, HasChildren, IsEmpty, LocalName, Name, NameTableRef,
    NamespaceUri, NodeKind, Outer, Inner, Prefix, Language, Subtree, Root, Parent, First, Child,
    Previous, Next, FirstField, NextField, Attribute, AttributeText, LookupPrefix, LookupUri,
    NamespaceText, Namespace, FirstNamespace, NextNamespace, FindId, Move, Descendant, Same,
    Compare, ChildType, ChildName, NextType, NextName, FollowingType, FollowingName, ChildrenType,
    ChildrenName, AncestorsType, AncestorsName, DescendantsType, DescendantsName, Select,
    SelectCompiled, Single, SingleCompiled, Match, MatchCompiled, WriteSubtree,
    SetValue, DeleteSelf, SetInner, ReplaceXml, CreateAttribute, AppendXml, PrependXml,
    BeforeXml, AfterXml, AppendElement, PrependElement, BeforeElement, AfterElement,
};
enum Special : uint32_t { PathKind = 150, ResultKind, SpaceScope, Order, Resolver, LongType, DoubleType };
struct Api {
    uint32_t owner;
    std::string_view name;
    Op op;
    uint32_t result, a = None, b = None, c = None, d = None;
};
constexpr Api api[] = {
    {XPathNavigator, "SetValue", Op::SetValue, VoidType, TextType},
    {XPathNavigator, "DeleteSelf", Op::DeleteSelf, VoidType},
    {XPathNavigator, "set_InnerXml", Op::SetInner, VoidType, TextType},
    {XPathNavigator, "set_OuterXml", Op::ReplaceXml, VoidType, TextType},
    {XPathNavigator, "ReplaceSelf", Op::ReplaceXml, VoidType, TextType},
    {XPathNavigator, "AppendChild", Op::AppendXml, VoidType, TextType},
    {XPathNavigator, "PrependChild", Op::PrependXml, VoidType, TextType},
    {XPathNavigator, "InsertBefore", Op::BeforeXml, VoidType, TextType},
    {XPathNavigator, "InsertAfter", Op::AfterXml, VoidType, TextType},
    {XPathNavigator, "CreateAttribute", Op::CreateAttribute, VoidType, TextType, TextType, TextType, TextType},
    {XPathNavigator, "AppendChildElement", Op::AppendElement, VoidType, TextType, TextType, TextType, TextType},
    {XPathNavigator, "PrependChildElement", Op::PrependElement, VoidType, TextType, TextType, TextType, TextType},
    {XPathNavigator, "InsertElementBefore", Op::BeforeElement, VoidType, TextType, TextType, TextType, TextType},
    {XPathNavigator, "InsertElementAfter", Op::AfterElement, VoidType, TextType, TextType, TextType, TextType},
    {XPathDocument, ".ctor", Op::Construct, VoidType, Input},
    {XPathDocument, ".ctor", Op::Construct, VoidType, XmlReader},
    {XPathDocument, ".ctor", Op::Construct, VoidType, XmlReader, SpaceEnum},
    {XPathDocument, "CreateNavigator", Op::NewCursor, XPathNavigator},
    {IXPathNavigable, "CreateNavigator", Op::NewCursor, XPathNavigator},
    {XPathExtensions, "CreateNavigator", Op::FromNode, XPathNavigator, XNode},
    {XPathExtensions, "CreateNavigator", Op::FromNode, XPathNavigator, XNode, XmlNameTable},
    {XDocumentExtensions, "ToXPathNavigable", Op::WrapNode, IXPathNavigable, XNode},
    {XPathExtensions, "XPathSelectElement", Op::SelectElement, XElement, XNode, TextType},
    {XPathExtensions, "XPathSelectElement", Op::SelectElement, XElement, XNode, TextType, Resolver},
    {XPathNodeIterator, "Clone", Op::Copy, XPathNodeIterator},
    {XPathNodeIterator, "MoveNext", Op::Advance, BoolType},
    {XPathNodeIterator, "get_Count", Op::Length, IntType},
    {XPathNodeIterator, "get_CurrentPosition", Op::Position, IntType},
    {XPathNodeIterator, "get_Current", Op::CurrentItem, XPathNavigator},
    {XPathExpression, "Clone", Op::Copy, XPathExpression},
    {XPathExpression, "Compile", Op::Compile, XPathExpression, TextType},
    {XPathExpression, "Compile", Op::Compile, XPathExpression, TextType, Resolver},
    {XPathExpression, "get_Expression", Op::Source, TextType},
    {XPathExpression, "get_ReturnType", Op::Result, ResultKind},
    {XPathExpression, "SetContext", Op::SetContext, VoidType, XmlNamespaceManager},
    {XPathExpression, "SetContext", Op::SetContext, VoidType, Resolver},
    {XPathItem, "get_IsNode", Op::IsNode, BoolType},
    {XPathItem, "get_Value", Op::Value, TextType},
    {XPathItem, "get_ValueAsBoolean", Op::Boolean, BoolType},
    {XPathItem, "get_ValueAsLong", Op::Long, LongType},
    {XPathItem, "get_ValueAsInt", Op::Integer, IntType},
    {XPathItem, "get_ValueAsDouble", Op::Double, DoubleType},
    {XPathNavigator, "Clone", Op::Copy, XPathNavigator},
    {XPathNavigator, "CreateNavigator", Op::Copy, XPathNavigator},
    {XPathNavigator, "Compile", Op::Compile, XPathExpression, TextType},
    {XPathNavigator, "get_BaseURI", Op::BaseUri, TextType},
    {XPathNavigator, "get_CanEdit", Op::CanEdit, BoolType},
    {XPathNavigator, "get_HasAttributes", Op::HasAttributes, BoolType},
    {XPathNavigator, "get_HasChildren", Op::HasChildren, BoolType},
    {XPathNavigator, "get_IsEmptyElement", Op::IsEmpty, BoolType},
    {XPathNavigator, "get_LocalName", Op::LocalName, TextType},
    {XPathNavigator, "get_Name", Op::Name, TextType},
    {XPathNavigator, "get_NameTable", Op::NameTableRef, XmlNameTable},
    {XPathNavigator, "get_NamespaceURI", Op::NamespaceUri, TextType},
    {XPathNavigator, "get_NodeType", Op::NodeKind, PathKind},
    {XPathNavigator, "get_OuterXml", Op::Outer, TextType},
    {XPathNavigator, "get_InnerXml", Op::Inner, TextType},
    {XPathNavigator, "get_Prefix", Op::Prefix, TextType},
    {XPathNavigator, "get_XmlLang", Op::Language, TextType},
    {XPathNavigator, "WriteSubtree", Op::WriteSubtree, VoidType, XmlWriter},
    {XPathNavigator, "ReadSubtree", Op::Subtree, XmlReader},
    {XPathNavigator, "MoveToRoot", Op::Root, VoidType},
    {XPathNavigator, "MoveToParent", Op::Parent, BoolType},
    {XPathNavigator, "MoveToFirst", Op::First, BoolType},
    {XPathNavigator, "MoveToFirstChild", Op::Child, BoolType},
    {XPathNavigator, "MoveToPrevious", Op::Previous, BoolType},
    {XPathNavigator, "MoveToNext", Op::Next, BoolType},
    {XPathNavigator, "MoveToFirstAttribute", Op::FirstField, BoolType},
    {XPathNavigator, "MoveToNextAttribute", Op::NextField, BoolType},
    {XPathNavigator, "MoveToAttribute", Op::Attribute, BoolType, TextType, TextType},
    {XPathNavigator, "GetAttribute", Op::AttributeText, TextType, TextType, TextType},
    {IXmlNamespaceResolver, "LookupPrefix", Op::LookupPrefix, TextType, TextType},
    {IXmlNamespaceResolver, "LookupNamespace", Op::LookupUri, TextType, TextType},
    {XPathNavigator, "LookupPrefix", Op::LookupPrefix, TextType, TextType},
    {XPathNavigator, "LookupNamespace", Op::LookupUri, TextType, TextType},
    {XPathNavigator, "GetNamespace", Op::NamespaceText, TextType, TextType},
    {XPathNavigator, "MoveToNamespace", Op::Namespace, BoolType, TextType},
    {XPathNavigator, "MoveToFirstNamespace", Op::FirstNamespace, BoolType},
    {XPathNavigator, "MoveToFirstNamespace", Op::FirstNamespace, BoolType, SpaceScope},
    {XPathNavigator, "MoveToNextNamespace", Op::NextNamespace, BoolType},
    {XPathNavigator, "MoveToNextNamespace", Op::NextNamespace, BoolType, SpaceScope},
    {XPathNavigator, "MoveToId", Op::FindId, BoolType, TextType},
    {XPathNavigator, "MoveTo", Op::Move, BoolType, XPathNavigator},
    {XPathNavigator, "IsDescendant", Op::Descendant, BoolType, XPathNavigator},
    {XPathNavigator, "IsSamePosition", Op::Same, BoolType, XPathNavigator},
    {XPathNavigator, "ComparePosition", Op::Compare, Order, XPathNavigator},
    {XPathNavigator, "MoveToChild", Op::ChildType, BoolType, PathKind},
    {XPathNavigator, "MoveToChild", Op::ChildName, BoolType, TextType, TextType},
    {XPathNavigator, "MoveToNext", Op::NextType, BoolType, PathKind},
    {XPathNavigator, "MoveToNext", Op::NextName, BoolType, TextType, TextType},
    {XPathNavigator, "MoveToFollowing", Op::FollowingType, BoolType, PathKind},
    {XPathNavigator, "MoveToFollowing", Op::FollowingType, BoolType, PathKind, XPathNavigator},
    {XPathNavigator, "MoveToFollowing", Op::FollowingName, BoolType, TextType, TextType},
    {XPathNavigator, "MoveToFollowing", Op::FollowingName, BoolType, TextType, TextType, XPathNavigator},
    {XPathNavigator, "SelectChildren", Op::ChildrenType, XPathNodeIterator, PathKind},
    {XPathNavigator, "SelectChildren", Op::ChildrenName, XPathNodeIterator, TextType, TextType},
    {XPathNavigator, "SelectAncestors", Op::AncestorsType, XPathNodeIterator, PathKind, BoolType},
    {XPathNavigator, "SelectAncestors", Op::AncestorsName, XPathNodeIterator, TextType, TextType, BoolType},
    {XPathNavigator, "SelectDescendants", Op::DescendantsType, XPathNodeIterator, PathKind, BoolType},
    {XPathNavigator, "SelectDescendants", Op::DescendantsName, XPathNodeIterator, TextType, TextType, BoolType},
    {XPathNavigator, "Select", Op::Select, XPathNodeIterator, TextType},
    {XPathNavigator, "Select", Op::Select, XPathNodeIterator, TextType, Resolver},
    {XPathNavigator, "Select", Op::SelectCompiled, XPathNodeIterator, XPathExpression},
    {XPathNavigator, "SelectSingleNode", Op::Single, XPathNavigator, TextType},
    {XPathNavigator, "SelectSingleNode", Op::Single, XPathNavigator, TextType, Resolver},
    {XPathNavigator, "SelectSingleNode", Op::SingleCompiled, XPathNavigator, XPathExpression},
    {XPathNavigator, "Matches", Op::Match, BoolType, TextType},
    {XPathNavigator, "Matches", Op::MatchCompiled, BoolType, XPathExpression},
};

bool part(Shape& raw, uint32_t tag, Type& value) {
    if (tag < PathKind) return xml_cursor::part(raw, tag, value);
    if (tag == LongType || tag == DoubleType) {
        value = project(tag == LongType ? 10 : 13);
        return raw.take({static_cast<uint8_t>(tag == LongType ? 10 : 13)});
    }
    uint32_t token = 0;
    if (tag == Resolver) {
        value = {Kind::XmlSettings, IXmlNamespaceResolver};
        return raw.take({0x12}) && raw.type_ref(token) &&
            assembly_type_ref(raw.module(), token & 0xffffffu, "IXmlNamespaceResolver", "System.Xml", xml_scope);
    }
    if (!raw.take({0x11}) || !raw.type_ref(token)) return false;
    value = {Kind::I32};
    const auto name = tag == PathKind ? "XPathNodeType" : tag == Order ? "XmlNodeOrder" :
                      tag == ResultKind ? "XPathResultType" : "XPathNamespaceScope";
    return assembly_type_ref(raw.module(), token & 0xffffffu, name,
                             tag == Order ? "System.Xml" : "System.Xml.XPath", xml_scope);
}

bool bind(const BindingRequest& request, Type owner, Call& result) {
    for (const auto& item : api) {
        if (owner.token != item.owner && !(owner.token == XPathNavigator && item.owner == XPathItem)) continue;
        if (request.name != item.name) continue;
        Signature sig;
        sig.instance = owner.token != XPathExtensions && owner.token != XDocumentExtensions &&
                       !(owner.token == XPathExpression && item.op == Op::Compile);
        const uint8_t count = item.d != None ? 4 : item.c != None ? 3 : item.b != None ? 2 : item.a != None ? 1 : 0;
        auto raw = request.shape;
        if (!raw.take({static_cast<uint8_t>(sig.instance ? 0x20 : 0), count}) ||
            !part(raw, item.result, sig.result)) continue;
        sig.parameters.resize(count);
        if ((count && !part(raw, item.a, sig.parameters[0])) ||
            (count > 1 && !part(raw, item.b, sig.parameters[1])) ||
            (count > 2 && !part(raw, item.c, sig.parameters[2])) ||
            (count > 3 && !part(raw, item.d, sig.parameters[3])) || !raw.end()) continue;
        result = {std::move(sig), owner, request.token, Builtin::XmlSettings, static_cast<uint32_t>(item.op)};
        return true;
    }
    return false;
}
}  // namespace xml_navigation
