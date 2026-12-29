#ifndef NOVACLR_BCL_NET10_LAYOUT_QUERIES_H
#define NOVACLR_BCL_NET10_LAYOUT_QUERIES_H

#include "metadata/image.h"

#include <string_view>

namespace novaclr::bcl::net10 {

// Implementation packages can encode target layout as a literal IL return.
// A matching assembly identity alone does not prove the active pointer width
// or string layout. Keep these static i32() queries on the VM's layout path.
inline bool requires_vm_layout(std::string_view identity, const metadata::Method& method) {
    constexpr std::string_view core =
        "System.Private.CoreLib, Version=10.0.0.0, Culture=neutral, PublicKeyToken=7cec85d7bea7798e, Flags=0";
    if (identity != core || !method.supported || method.signature != "i32()") return false;
    return (method.name == "get_Size" && (method.type == "System.IntPtr" || method.type == "System.UIntPtr")) ||
           (method.name == "get_OffsetToStringData" &&
            method.type == "System.Runtime.CompilerServices.RuntimeHelpers");
}

}  // namespace novaclr::bcl::net10

#endif
