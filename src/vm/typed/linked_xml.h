#ifndef NOVACLR_VM_TYPED_LINKED_XML_H
#define NOVACLR_VM_TYPED_LINKED_XML_H

#include "metadata/member_ref.h"

#include <cstdint>
#include <string_view>
#include <vector>

namespace novaclr::vm::typed {

inline constexpr std::string_view xml_reader_writer_identity =
    "System.Xml.ReaderWriter, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view xml_private_identity =
    "System.Private.Xml, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";

inline bool linked_xml_convert(const metadata::MemberIdentity& ref) {
    if (ref.type != "System.Xml.XmlConvert" ||
        (ref.assembly != xml_reader_writer_identity && ref.assembly != xml_private_identity)) return false;
    if (ref.signature == std::vector<uint8_t>{0, 1, 2, 3})
        return ref.name == "IsXmlChar" || ref.name == "IsWhitespaceChar" || ref.name == "IsPublicIdChar" ||
               ref.name == "IsNCNameChar" || ref.name == "IsStartNCNameChar";
    return (ref.name == "IsXmlSurrogatePair" && ref.signature == std::vector<uint8_t>{0, 2, 2, 3, 3}) ||
           (ref.name == "ToString" && ref.signature == std::vector<uint8_t>{0, 1, 14, 2});
}

}  // namespace novaclr::vm::typed

#endif
