#include "platform_sync_services.h"

#include "il/decode.h"
#include "metadata/cli_image.h"
#include "types/layout_table.h"
#include "vm/managed_access.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"

#include <algorithm>
#include <climits>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace novaclr::bcl::net10 {
namespace {

using ir::Kind;
using ir::ManagedBinding;
using ir::ManagedOp;
using ir::ValueType;
using types::BindingScope;
using types::Definition;
using types::FieldId;
using types::InstantiationTable;
using types::LayoutTable;
using types::MethodId;
using types::TypeId;

constexpr std::string_view core_mvid = "1676f84744ccdb4091dba39140060003";

// Exact CoreLib 10.0.14 win-x64 IL & local-signature blobs for all pinned
// Pillars 1-3 wrappers and cold exception guards (ADR-0035 / DESIGN-037).
constexpr std::string_view il_060000de =
    "02fe152e000002020a06e0284401000616e00a2a";
constexpr std::string_view locals_060000de = "070145101180b8";

constexpr std::string_view il_0600417d =
    "23ffffffffffffef7f0a23ffffffffffffef7f0b287e4100062628ed3e0006162f0c20ffff0000"
    "80940d0004162a7ea42000042040420f006a5b176a580c160d388f0000001e13051105185a1305"
    "28f399000613041613062b0c28ed3e0006261106175813061106110532ee28f399000611045913"
    "0411040832cd0611046c11056c5b28730600060a11051a5b13051105185a130528f39900061304"
    "1613072b0c287e410006261107175813071107110532ee28f3990006110459130411040832cd07"
    "11046c11056c5b28730600060b0917580d091f0a3f69ffffff062300000000000014405a075b69"
    "2088130000287506000680940d00047e940d00041bfe0216fe012a";
constexpr std::string_view locals_0600417d = "07080d0d0a080a080808";

constexpr std::string_view il_060005c8 =
    "021632040219312172df060070283b210006168c42010002198c4201000228581f000673a00c00"
    "067a7367130006250228c605000673681300062a";

constexpr std::string_view il_0600402e =
    "0f0228664000062d140f02286840000602285a4000062c373818010000027b1d0d00040f022865"
    "4000063323027b1f0d00041758130711072c0a0211077d1f0d0004042a282d230006736a400006"
    "7a032d071673644000062a280799000617267e230d00040a0639d80000007e240d00040b027b20"
    "0d00040c08162f0f02081758687d200d000438b800000002081204285c4000060d091740940000"
    "0011042c02060c16130811081f0a1628794000061108175868251308082f3102285d4000060d09"
    "172ee0092d2311042c6807282d4000062c60027b200d00040c08062f5502081758687d200d0004"
    "2b4902285e4000060d11042c3a07282d4000062c32092d17027b200d00040c08062f2402081758"
    "687d200d00042b18027b200d00040c0208163003072b04081759687d200d000409182e0f020f02"
    "28654000067d1d0d0004042a7efd2100041a20004000006a6ffe9a00061305027b220d0004252d"
    "09260211052832400006130602285f4000062dc2007f1c0d000428f63d000626166a130911052c"
    "127efd210004026f509c000628f39900061309120a0203288741000616130b03163207286d0500"
    "062b0116130c03130d1106110d027341400006130f120f284f40000614166f1e3f00062c551613"
    "102b1e0228604000062c0517130b2b1611101f0a1628794000061110175868131011100632dd11"
    "0b2d290228614000062c0517130b2b1c110d1632a6286d050006110c59130e110e03340803110e"
    "59130d2b8f110b2c3e020f0228654000067d1d0d000411052c2828f39900061109596c23000000"
    "0065cdcd415a7ea42000046c5b13117efd21000411116f529c0006041312de22de08120a288941"
    "0006dcde0926022862400006fe1a0228624000061673644000062a11122a";
constexpr std::string_view locals_0600402e =
    "0713060606118f2c0202128eac09060a118fbc02080809118f28060d118f30";

constexpr std::string_view il_06004033 =
    "020328634000062c0c027b220d00046fe53f0006262a";

constexpr std::string_view il_0600402a =
    "1200027b1d0d00042864400006120028664000062c161200286540000628674000060b12012865"
    "4000062e0528aa24000602282c4000062a";
constexpr std::string_view locals_0600402a = "0702118f30118f30";

constexpr std::string_view il_0600402b =
    "027b1d0d00040f0128654000062e0528aa24000602282c4000062a";

constexpr std::string_view il_06004026 =
    "031572b3070070283400002b020328284000062a";

constexpr std::string_view il_06003f19 =
    "0f0028292500066a25156a728e3f0170287d0a002b2520ffffff7f6a728e3f0170286f01002b692a";

constexpr std::string_view il_06000559 =
    "0272d503007028990c000602288a0500062a";

constexpr std::string_view il_0600058a =
    "2000010000e0fe0f2080000000730900000a0c12000828fe4b00062b0812000728034c00060212"
    "0028044c0006120028024c000628e5000006250b6e120028024c00066a30d7072d1528d17a0006"
    "20cb0000003309120028154c0006142a12000728014c00061200fe160d0500026fef0600062a";
constexpr std::string_view locals_0600058a = "0703119434091511871c0103";

constexpr std::string_view il_0600058b =
    "2000010000e0fe0f2080000000730900000a0a0206280200002b1200282b00000a28e50000060b"
    "0716360c076e1200282b00000a6a3102142a12001607280c00000a0c1202fe160600001b6fef06"
    "00062a";
constexpr std::string_view locals_0600058b = "07031511871c0103091511871c0103";

constexpr std::string_view il_06003a16 =
    "7edb0b00040a03282b3a00060c7ee110000a0d092c4808098e69344209088f200300027bfb0b00"
    "04282b03002b0b072c2d09088f20030002147dfb0b0004066ffd9a00062c1606076ff306000607"
    "8e690228e210000a086fe0390006072a027be010000a13040811048e6934441104089a13051105"
    "2c3011056f213a0006282b03002b0b072c20066ffd9a00062c1606076ff3060006078e690228e2"
    "10000a086fe0390006072a08282c3a000610012b14032d0628a801002b2a0372ec720170283200"
    "002b0316288b08002b0b066ffd9a00062c3b076ff30600061306061106078e690228e210000a15"
    "6fe0390006061106078e690228e210000a1508027be010000a8e692f03182b01176fe1390006072a";
constexpr std::string_view locals_06003a16 =
    "0707128c4c1d1300081d118c801d128c84128c8408";

constexpr std::string_view il_06003a17 =
    "032d06182873240006038e69282b3a00060a7ee110000a252d07260228e310000a0b160c170d06"
    "078e69345f170c042c06032886020006038e6906282c3a00062e102827210006729b020070738a"
    "0c00067a07068f20030002257bfb0b0004130503731e3a0006812003000211052c1b027be01000"
    "0a069a252d0826020628e410000a11056f203a00060d7edb0b0004130411046ffd9a00062c4303"
    "8e2c3f1104036ff3060006038e690228e210000a6fe239000608095f2d241104036ff306000603"
    "8e690228e210000a082d03152b0106082d03172b01166fe53900062a";
constexpr std::string_view locals_06003a17 =
    "0706081d118c800202128c4c1281d0";

constexpr std::string_view il_06003a18 =
    "286d0500060a282d3a00060b7edb0b00040c086ffd9a00062c080806076fe4390006027be01000"
    "0a0d1613042b1d0911049a252d03262b0d060228e210000a0728223a0006110417581304110409"
    "8e6932dc071840ca000000086ffd9a00062d3e027be510000a6fe610000a13052b1511056fe710"
    "000a1306120628e810000a288602000611056f47a100062de2dd7c01000011052c0711056fa415"
    "0006dc027be510000a6fe610000a13052b5b11056fe710000a1307120728e810000a1308161309"
    "2b3c110811098f200300027cfb0b000414288c08002b75b800001b130a110a2c1708110a6ff306"
    "0006110a8e690228e210000a6fe3390006110917581309110911088e6932bc11056f47a100062d"
    "9cddf800000011052c0711056fa4150006dc0717330920983a0000130c2b072030750000130c11"
    "0c130b027be510000a6fe610000a130538a800000011056fe710000a130d120d28e810000a130e"
    "16130f3883000000110e110f8f200300027bfb0b00042c6d110e110f8f200300027bfc0b000413"
    "1011102d11110e110f8f20030002067dfc0b00042b48061110596a110b6e323e110e110f8f2003"
    "00027cfb0b000414288c08002b75b800001b131111112c1f086ffd9a00062c170811116ff30600"
    "0611118e690228e210000a6fe3390006110f1758130f110f110e8e693f72ffffff11056f47a100"
    "063a4cffffffde0c11052c0711056fa4150006dc172a";
constexpr std::string_view locals_06003a18 =
    "071208118c94128c4c1d128c84081512ab28011511ab58021d118c801c1511ab58021d118c801c"
    "1511ab58021d118c801c1d118c80081d130009091511ab58021d118c801c1d118c8008081d1300";

constexpr std::string_view il_0600065c =
    "030436070304288101002b02033402032a02043602042a022a";

constexpr std::string_view il_060009b8 =
    "0228e20900060f01282b00000a351a0f017bf601000a027c830300040228e2090006e028c40100"
    "2b2a284b2400062a";

constexpr std::string_view il_06001ce5 =
    "027b1e08000a0f01286307000a351a0f017b2308000a027b1d08000a027b1e08000ae028b70400"
    "2b2a284b2400062a";

constexpr std::string_view il_06001e86 =
    "027b5009000a0f01286307000a351a0f017b2308000a027b2308000a027b5009000ae028b70400"
    "2b2a284b2400062a";

constexpr std::string_view il_06000f20 =
    "0272ad03007028990c0006026fe2090006172e0b280822000673101300067a02166fe10900062a";

constexpr std::string_view il_06003e2e =
    "021428990c000602282f3e00062d060228323e00062a";

constexpr std::string_view il_06003e36 =
    "03472c0528373e0006021428990c000602282f3e00062d060228323e00060317522a";

constexpr std::string_view il_06003e3b =
    "021428990c00060228383e00060a062d012a0602283a3e00062a";
constexpr std::string_view locals_06003e3b = "0701118e4c";

constexpr std::string_view il_06008231 =
    "038c0400001b2d061a2873240006027b891b000a0a160b06120128363e000602fe137b8b1b000a"
    "0312026f8d1b000a152e071f36286f240006020304288e1b000ade0a072c0606283b3e0006dc2a";
constexpr std::string_view locals_06008231 = "07031c021c";

constexpr std::string_view il_060005e8 =
    "02720707007028990c000602281b81000628468100062c060228e70500062a";
constexpr std::string_view il_060005ea =
    "02720707007028990c000602281b81000628468100062c0c0f00289500002b28e90500062a";

constexpr std::string_view il_06000ccb = "152894240006142a";
constexpr std::string_view il_06000cd0 = "1528942400061200fe150400001b062a";
constexpr std::string_view locals_06000cd0 = "07011300";

constexpr std::string_view il_06008248 =
    "027ba51b000a162f052896240006027ba71b000a2a";

constexpr std::string_view il_06008259 =
    "027bb01b000a2c0b283922000673c51800067a2a";

constexpr std::string_view il_06001951 =
    "022d17032d03042c071f2128752400061200fe150b00001b062a036e046e58026fe20900066e36"
    "071f212875240006026fbf09000603e028bf01002b0473f501000a2a";
constexpr std::string_view locals_06001951 = "0701151187000103";

constexpr std::string_view il_060003c8 =
    "0f0028cf0300060f00284b0400060f00284d040006602d1f0f00284c0400060a02282c0400062d"
    "060616320b062a06650a06163002062a28e722000673301c00067a";
constexpr std::string_view locals_060003c8 = "070108";

constexpr std::string_view il_06000ef8 = "28e222000673301c00067a";
constexpr std::string_view il_06000ef9 = "28e122000673301c00067a";
constexpr std::string_view il_06000efa = "28ec22000673301c00067a";
constexpr std::string_view il_06000efb = "28e622000673301c00067a";
constexpr std::string_view il_06000efc = "28ef22000673301c00067a";
constexpr std::string_view il_06000efd = "28e722000673301c00067a";
constexpr std::string_view il_06000efe = "28f022000673301c00067a";
constexpr std::string_view il_06000eff = "28e822000673301c00067a";
constexpr std::string_view il_06000f00 = "28f122000673301c00067a";
constexpr std::string_view il_06002449 = "73b81500067a";
constexpr std::string_view il_0600244a = "739e0c00067a";
constexpr std::string_view il_060082c7 =
    "027ba3160004d06101000228810a00066fa615000674610100020a062c1e0604038c2b00001b"
    "027ba31600046fa31500060b072c07020728bb8200062a";
constexpr std::string_view locals_060082c7 = "07021285840e";

constexpr std::string_view il_0600058f = "285305000680640200042a";

constexpr PlatformSyncServiceDescriptor descriptors[] = {
    {PlatformSyncService::None, true, true, false, false},
    {PlatformSyncService::ProcessorNumberEx, true, true, false, false},
    {PlatformSyncService::ProcessorSpeedCheck, true, true, false, false},
    {PlatformSyncService::ProcessorCount, true, false, false, false},
    {PlatformSyncService::CurrentManagedThreadId, false, false, false, false},
    {PlatformSyncService::GcGetMemoryInfo, true, false, false, false},
    {PlatformSyncService::FailContendedLockWait, true, true, false, false},
    {PlatformSyncService::EmptyEnvironmentVariable, true, true, true, false},
    {PlatformSyncService::ThrowLockRecursion, true, true, false, false},
    {PlatformSyncService::ThrowLockExitUnowned, true, true, false, false},
    {PlatformSyncService::ThrowIfNullPlatformArg, true, true, false, false},
    {PlatformSyncService::ThrowArrayPoolNull, true, true, false, false},
    {PlatformSyncService::ThrowArrayPoolNotFromPool, true, true, false, false},
    {PlatformSyncService::ThrowIfNegativeInt32, true, true, false, false},
    {PlatformSyncService::ThrowIfLessThanInt32, true, true, false, false},
    {PlatformSyncService::ThrowIfLessThanInt64, true, true, false, false},
    {PlatformSyncService::ThrowIfGreaterThanInt64, true, true, false, false},
    {PlatformSyncService::ThrowGcKindOutOfRange, true, true, false, false},
    {PlatformSyncService::ClearArrayPoolBuffer, true, true, false, false},
    {PlatformSyncService::ThrowMathMinMaxUInt32, true, true, false, false},
    {PlatformSyncService::ThrowDestinationTooShort, true, true, false, false},
    {PlatformSyncService::ThrowNeedSingleChar, true, true, false, false},
    {PlatformSyncService::ThrowArgumentOutOfRangeArg, true, true, false, false},
    {PlatformSyncService::ThrowArgumentResource, true, true, false, false},
    {PlatformSyncService::ThrowInvalidOperation, true, true, false, false},
    {PlatformSyncService::ThrowOverflow, true, true, false, false},
    {PlatformSyncService::ThrowIndexOutOfRange, true, true, false, false},
    {PlatformSyncService::FailCustomFormatter, true, true, false, false},
};

bool matches_hex(Bytes bytes, std::string_view hex) noexcept {
    constexpr char digits[] = "0123456789abcdef";
    if (hex.size() % 2 != 0u || bytes.size != hex.size() / 2) {
        return false;
    }
    for (std::size_t i = 0; i < bytes.size; ++i) {
        if (digits[bytes.data[i] >> 4] != hex[2 * i] ||
            digits[bytes.data[i] & 15u] != hex[2 * i + 1]) {
            return false;
        }
    }
    return true;
}

bool authenticated_corelib(const BindingScope& scope, std::uint32_t image) {
    if (scope.core_library() != image || !scope.is_framework(image)) {
        return false;
    }
    const auto& tables = scope.image(image).tables();
    return matches_hex(tables.guid(tables.column(1, 2)), core_mvid);
}

bool valid_method_token(const metadata::CliImage& image, std::uint32_t token) {
    const auto rid = token & 0x00ffffffu;
    return (token >> 24) == 6u && rid != 0u && rid <= image.tables().rows(6);
}

bool matches_qcall_import(const metadata::CliImage& image, std::uint32_t token,
                          std::string_view entry_name) {
    const auto& rows = image.tables();
    const auto forwarded = ((token & 0xffffffu) << 1) | 1u;
    bool found = false;
    for (std::uint32_t i = 1; i <= rows.rows(28); ++i) {
        const auto row = 0x1c000000u | i;
        if (rows.column(row, 1) != forwarded) {
            continue;
        }
        const auto module = 0x1a000000u | rows.column(row, 3);
        if (found || rows.column(row, 0) != 0x101u ||
            rows.string(rows.column(row, 2)) != entry_name ||
            rows.string(rows.column(module, 0)) != "QCall") {
            return false;
        }
        found = true;
    }
    return found;
}

bool matches_simple_wrapper(const metadata::CliImage& image, std::uint32_t token,
                            std::uint32_t owner_token, std::uint32_t flags,
                            std::uint32_t impl_flags, std::string_view name,
                            std::string_view sig, std::uint32_t local_sig_token,
                            std::string_view local_sig_hex, std::string_view il_hex) {
    if (!valid_method_token(image, token)) {
        return false;
    }
    const auto info = image.method(token);
    if (info.owner != owner_token || info.flags != flags || info.impl_flags != impl_flags ||
        info.name != name || !info.rva || !matches_hex(info.signature, sig)) {
        return false;
    }
    const auto body = image.body(token);
    if (body.has_eh || body.local_signature != local_sig_token || !matches_hex(body.il, il_hex)) {
        return false;
    }
    if (local_sig_token) {
        const auto& tables = image.tables();
        if (!matches_hex(tables.blob(tables.column(local_sig_token, 0)), local_sig_hex)) {
            return false;
        }
    }
    return true;
}

bool matches_lock_try_enter_slow(const metadata::CliImage& image) {
    constexpr std::uint32_t token = 0x0600402eu;
    if (!valid_method_token(image, token)) {
        return false;
    }
    const auto info = image.method(token);
    if (info.owner != 0x020003c8u || info.flags != 0x0081u || info.impl_flags != 0x0008u ||
        info.name != "TryEnterSlow" || !info.rva ||
        !matches_hex(info.signature, "2002118f3008118f30")) {
        return false;
    }
    const auto body = image.body(token);
    if (!body.has_eh || body.clauses.size() != 2u || body.local_signature != 0x11000726u ||
        !matches_hex(body.il, il_0600402e)) {
        return false;
    }
    const auto& c0 = body.clauses[0];
    const auto& c1 = body.clauses[1];
    if (c0.flags != 2u || c0.try_offset != 0x1a2u || c0.try_length != 0xc9u ||
        c0.handler_offset != 0x26bu || c0.handler_length != 0x8u ||
        c0.class_token_or_filter_offset != 0u) {
        return false;
    }
    if (c1.flags != 0u || c1.try_offset != 0x174u || c1.try_length != 0x101u ||
        c1.handler_offset != 0x275u || c1.handler_length != 0x9u ||
        c1.class_token_or_filter_offset != 0x020000a5u) {
        return false;
    }
    const auto& tables = image.tables();
    return matches_hex(tables.blob(tables.column(body.local_signature, 0)), locals_0600402e);
}

bool matches_shared_pool_trim(const metadata::CliImage& image) {
    constexpr std::uint32_t token = 0x06003a18u;
    if (!valid_method_token(image, token)) {
        return false;
    }
    const auto info = image.method(token);
    if (info.owner != 0x0200031eu || info.flags != 0x0086u || info.impl_flags != 0x0000u ||
        info.name != "Trim" || !info.rva || !matches_hex(info.signature, "200002")) {
        return false;
    }
    const auto body = image.body(token);
    if (!body.has_eh || body.clauses.size() != 3u || body.local_signature != 0x1100060cu ||
        !matches_hex(body.il, il_06003a18)) {
        return false;
    }
    const auto& c0 = body.clauses[0];
    const auto& c1 = body.clauses[1];
    const auto& c2 = body.clauses[2];
    if (c0.flags != 2u || c0.try_offset != 110u || c0.try_length != 37u ||
        c0.handler_offset != 147u || c0.handler_length != 12u ||
        c0.class_token_or_filter_offset != 0u) {
        return false;
    }
    if (c1.flags != 2u || c1.try_offset != 172u || c1.try_length != 107u ||
        c1.handler_offset != 279u || c1.handler_length != 12u ||
        c1.class_token_or_filter_offset != 0u) {
        return false;
    }
    if (c2.flags != 2u || c2.try_offset != 328u || c2.try_length != 187u ||
        c2.handler_offset != 515u || c2.handler_length != 12u ||
        c2.class_token_or_filter_offset != 0u) {
        return false;
    }
    const auto& tables = image.tables();
    return matches_hex(tables.blob(tables.column(body.local_signature, 0)), locals_06003a18);
}

bool matches_cwt_add(const metadata::CliImage& image) {
    constexpr std::uint32_t token = 0x06008231u;
    if (!valid_method_token(image, token)) {
        return false;
    }
    const auto info = image.method(token);
    if (info.owner != 0x02000744u || info.flags != 0x0086u || info.impl_flags != 0x0000u ||
        info.name != "Add" || !info.rva || !matches_hex(info.signature, "20020113001301")) {
        return false;
    }
    const auto body = image.body(token);
    if (!body.has_eh || body.clauses.size() != 1u || body.local_signature != 0x11000ac1u ||
        !matches_hex(body.il, il_06008231)) {
        return false;
    }
    const auto& c0 = body.clauses[0];
    if (c0.flags != 2u || c0.try_offset != 23u || c0.try_length != 44u ||
        c0.handler_offset != 67u || c0.handler_length != 10u ||
        c0.class_token_or_filter_offset != 0u) {
        return false;
    }
    const auto& tables = image.tables();
    return matches_hex(tables.blob(tables.column(body.local_signature, 0)), locals_06008231);
}

bool matches_direct_target(const metadata::CliImage& image, std::uint32_t token,
                           PlatformSyncService service) {
    if (!valid_method_token(image, token)) {
        return false;
    }
    const auto info = image.method(token);
    switch (service) {
    case PlatformSyncService::ProcessorCount:
        return token == 0x06000553u && info.owner == 0x0200008eu && info.flags == 0x2091u &&
               info.impl_flags == 0x0080u && !info.rva && info.name == "GetProcessorCount" &&
               matches_hex(info.signature, "000008") &&
               matches_qcall_import(image, token, "Environment_GetProcessorCount");
    case PlatformSyncService::CurrentManagedThreadId:
        return token == 0x06000548u && info.owner == 0x0200008eu && info.flags == 0x0896u &&
               info.impl_flags == 0x1000u && !info.rva &&
               info.name == "get_CurrentManagedThreadId" &&
               matches_hex(info.signature, "000008");
    case PlatformSyncService::GcGetMemoryInfo:
        return token == 0x060005c6u && info.owner == 0x02000098u && info.flags == 0x0091u &&
               info.impl_flags == 0x1000u && !info.rva && info.name == "GetMemoryInfo" &&
               matches_hex(info.signature, "00020112850c08");
    default:
        return false;
    }
}

bool matches_wrapper_token(const metadata::CliImage& image, std::uint32_t token) {
    switch (token) {
    case 0x060000deu:
        return matches_simple_wrapper(image, 0x060000deu, 0x02000008u, 0x0093u, 0x0000u,
                                      "GetCurrentProcessorNumberEx", "000109101180b8",
                                      0x1100003au, locals_060000de, il_060000de);
    case 0x0600417du:
        return matches_simple_wrapper(image, 0x0600417du, 0x020003ecu, 0x0093u, 0x0000u,
                                      "ProcessorNumberSpeedCheck", "000002",
                                      0x11000758u, locals_0600417d, il_0600417d);
    case 0x060005c8u:
        return matches_simple_wrapper(image, 0x060005c8u, 0x02000098u, 0x0096u, 0x0000u,
                                      "GetGCMemoryInfo", "0001118510118508",
                                      0u, {}, il_060005c8);
    case 0x0600402eu:
        return matches_lock_try_enter_slow(image);
    case 0x06004033u:
        return matches_simple_wrapper(image, 0x06004033u, 0x020003c8u, 0x0081u, 0x0008u,
                                      "SignalWaiterIfNecessary", "200101118f28",
                                      0u, {}, il_06004033);
    case 0x0600402au:
        return matches_simple_wrapper(image, 0x0600402au, 0x020003c8u, 0x0086u, 0x0008u,
                                      "Exit", "200001",
                                      0x11000724u, locals_0600402a, il_0600402a);
    case 0x0600402bu:
        return matches_simple_wrapper(image, 0x0600402bu, 0x020003c8u, 0x0081u, 0x0008u,
                                      "Exit", "200101118f30",
                                      0u, {}, il_0600402b);
    case 0x06004026u:
        return matches_simple_wrapper(image, 0x06004026u, 0x020003c8u, 0x0086u, 0x0000u,
                                      "TryEnter", "20010208",
                                      0u, {}, il_06004026);
    case 0x06003f19u:
        return matches_simple_wrapper(image, 0x06003f19u, 0x0200039cu, 0x0093u, 0x0000u,
                                      "ToTimeoutMilliseconds", "0001081187a4",
                                      0u, {}, il_06003f19);
    case 0x06000559u:
        return matches_simple_wrapper(image, 0x06000559u, 0x0200008eu, 0x0096u, 0x0000u,
                                      "GetEnvironmentVariable", "00010e0e",
                                      0u, {}, il_06000559);
    case 0x0600058au:
        return matches_simple_wrapper(image, 0x0600058au, 0x0200008eu, 0x0091u, 0x0000u,
                                      "GetEnvironmentVariableCore", "00010e0e",
                                      0x11000117u, locals_0600058a, il_0600058a);
    case 0x0600058bu:
        return matches_simple_wrapper(image, 0x0600058bu, 0x0200008eu, 0x0093u, 0x0000u,
                                      "GetEnvironmentVariableCore_NoArrayPool", "00010e0e",
                                      0x1100011fu, locals_0600058b, il_0600058b);
    case 0x06003a16u:
        return matches_simple_wrapper(image, 0x06003a16u, 0x0200031eu, 0x00c6u, 0x0000u,
                                      "Rent", "20011d130008",
                                      0x1100060au, locals_06003a16, il_06003a16);
    case 0x06003a17u:
        return matches_simple_wrapper(image, 0x06003a17u, 0x0200031eu, 0x00c6u, 0x0000u,
                                      "Return", "2002011d130002",
                                      0x1100060bu, locals_06003a17, il_06003a17);
    case 0x06003a18u:
        return matches_shared_pool_trim(image);
    case 0x0600065cu:
        return matches_simple_wrapper(image, 0x0600065cu, 0x020000a2u, 0x0096u, 0x0100u,
                                      "Clamp", "000309090909",
                                      0u, {}, il_0600065c);
    case 0x060009b8u:
        return matches_simple_wrapper(image, 0x060009b8u, 0x020000c9u, 0x0086u, 0x0100u,
                                      "CopyTo", "2001011511871c0103",
                                      0u, {}, il_060009b8);
    case 0x06001ce5u:
        return matches_simple_wrapper(image, 0x06001ce5u, 0x020001c0u, 0x0086u, 0x0100u,
                                      "CopyTo", "2001011511871c011300",
                                      0u, {}, il_06001ce5);
    case 0x06001e86u:
        return matches_simple_wrapper(image, 0x06001e86u, 0x020001c7u, 0x0086u, 0x0100u,
                                      "CopyTo", "2001011511871c011300",
                                      0u, {}, il_06001e86);
    case 0x06000f20u:
        return matches_simple_wrapper(image, 0x06000f20u, 0x02000111u, 0x0096u, 0x0000u,
                                      "ToChar", "0002030e128590",
                                      0u, {}, il_06000f20);
    case 0x06003e2eu:
        return matches_simple_wrapper(image, 0x06003e2eu, 0x02000391u, 0x0096u, 0x0000u,
                                      "Enter", "0001011c",
                                      0u, {}, il_06003e2e);
    case 0x06003e36u:
        return matches_simple_wrapper(image, 0x06003e36u, 0x02000391u, 0x0096u, 0x0000u,
                                      "Enter", "0002011c1002",
                                      0u, {}, il_06003e36);
    case 0x06003e3bu:
        return matches_simple_wrapper(image, 0x06003e3bu, 0x02000391u, 0x0096u, 0x0000u,
                                      "Exit", "0001011c",
                                      0x110006d7u, locals_06003e3b, il_06003e3b);
    case 0x06008231u:
        return matches_cwt_add(image);
    case 0x060005e8u:
        return matches_simple_wrapper(image, 0x060005e8u, 0x02000098u, 0x0096u, 0x0000u,
                                      "SuppressFinalize", "0001011c",
                                      0u, {}, il_060005e8);
    case 0x060005eau:
        return matches_simple_wrapper(image, 0x060005eau, 0x02000098u, 0x0096u, 0x0000u,
                                      "ReRegisterForFinalize", "0001011c",
                                      0u, {}, il_060005ea);
    case 0x06000ccbu:
        return matches_simple_wrapper(image, 0x06000ccbu, 0x020000fcu, 0x09e6u, 0x0000u,
                                      "get_Current", "20001c",
                                      0u, {}, il_06000ccb);
    case 0x06000cd0u:
        return matches_simple_wrapper(image, 0x06000cd0u, 0x020000fdu, 0x09e6u, 0x0000u,
                                      "get_Current", "20001300",
                                      0x11000250u, locals_06000cd0, il_06000cd0);
    case 0x06008248u:
        return matches_simple_wrapper(image, 0x06008248u, 0x02000746u, 0x09e6u, 0x0000u,
                                      "get_Current", "20001511ab580213001301",
                                      0u, {}, il_06008248);
    case 0x06008259u:
        return matches_simple_wrapper(image, 0x06008259u, 0x02000748u, 0x0081u, 0x0000u,
                                      "VerifyIntegrity", "200001",
                                      0u, {}, il_06008259);
    case 0x06001951u:
        return matches_simple_wrapper(image, 0x06001951u, 0x0200018bu, 0x0096u, 0x0100u,
                                      "AsSpan", "00031511870001030e0808",
                                      0x110001ecu, locals_06001951, il_06001951);
    case 0x060003c8u:
        return matches_simple_wrapper(image, 0x060003c8u, 0x02000081u, 0x0096u, 0x0000u,
                                      "ToInt32", "000108118204",
                                      0x1100000au, locals_060003c8, il_060003c8);
    case 0x06000ef8u:
        return matches_simple_wrapper(image, 0x06000ef8u, 0x02000111u, 0x0091u, 0x0000u,
                                      "ThrowCharOverflowException", "000001", 0u, {}, il_06000ef8);
    case 0x06000ef9u:
        return matches_simple_wrapper(image, 0x06000ef9u, 0x02000111u, 0x0091u, 0x0000u,
                                      "ThrowByteOverflowException", "000001", 0u, {}, il_06000ef9);
    case 0x06000efau:
        return matches_simple_wrapper(image, 0x06000efau, 0x02000111u, 0x0091u, 0x0000u,
                                      "ThrowSByteOverflowException", "000001", 0u, {}, il_06000efa);
    case 0x06000efbu:
        return matches_simple_wrapper(image, 0x06000efbu, 0x02000111u, 0x0091u, 0x0000u,
                                      "ThrowInt16OverflowException", "000001", 0u, {}, il_06000efb);
    case 0x06000efcu:
        return matches_simple_wrapper(image, 0x06000efcu, 0x02000111u, 0x0091u, 0x0000u,
                                      "ThrowUInt16OverflowException", "000001", 0u, {}, il_06000efc);
    case 0x06000efdu:
        return matches_simple_wrapper(image, 0x06000efdu, 0x02000111u, 0x0091u, 0x0000u,
                                      "ThrowInt32OverflowException", "000001", 0u, {}, il_06000efd);
    case 0x06000efeu:
        return matches_simple_wrapper(image, 0x06000efeu, 0x02000111u, 0x0091u, 0x0000u,
                                      "ThrowUInt32OverflowException", "000001", 0u, {}, il_06000efe);
    case 0x06000effu:
        return matches_simple_wrapper(image, 0x06000effu, 0x02000111u, 0x0091u, 0x0000u,
                                      "ThrowInt64OverflowException", "000001", 0u, {}, il_06000eff);
    case 0x06000f00u:
        return matches_simple_wrapper(image, 0x06000f00u, 0x02000111u, 0x0091u, 0x0000u,
                                      "ThrowUInt64OverflowException", "000001", 0u, {}, il_06000f00);
    case 0x06002449u:
        return matches_simple_wrapper(image, 0x06002449u, 0x020001e3u, 0x0093u, 0x0000u,
                                      "ThrowIndexOutOfRangeException", "000001", 0u, {}, il_06002449);
    case 0x0600244au:
        return matches_simple_wrapper(image, 0x0600244au, 0x020001e3u, 0x0093u, 0x0000u,
                                      "ThrowArgumentOutOfRangeException", "000001", 0u, {}, il_0600244a);
    case 0x060082c7u:
        return matches_simple_wrapper(image, 0x060082c7u, 0x02000780u, 0x0081u, 0x0008u,
                                      "AppendCustomFormatter", "300102011e000e",
                                      0x1100033fu, locals_060082c7, il_060082c7);
    default:
        return false;
    }
}

void append_u32_le(std::vector<std::uint8_t>& code, std::uint32_t value) {
    code.push_back(static_cast<std::uint8_t>(value & 0xffu));
    code.push_back(static_cast<std::uint8_t>((value >> 8) & 0xffu));
    code.push_back(static_cast<std::uint8_t>((value >> 16) & 0xffu));
    code.push_back(static_cast<std::uint8_t>((value >> 24) & 0xffu));
}

void append_call_ret(std::vector<std::uint8_t>& code, std::uint32_t token) {
    code.push_back(0x28u);  // call
    append_u32_le(code, token);
    code.push_back(0x2au);  // ret
}

bool is_reference_type(const InstantiationTable& table, TypeId id) {
    if (!id) {
        return false;
    }
    const auto& t = table.type(id);
    if (t.open_definition) {
        return false;
    }
    if (t.element == 0x0eu || t.element == 0x1cu || t.element == 0x1du) {
        return true;
    }
    return t.element == 0u && !table.is_value_type(id);
}

bool derives_from(const InstantiationTable& table, TypeId derived, TypeId base) {
    if (!derived || !base) {
        return false;
    }
    if (derived == base) {
        return true;
    }
    const auto& base_info = table.type(base);
    if (base_info.element == 0x1cu) {
        return is_reference_type(table, derived);
    }
    if (!is_reference_type(table, derived) || base_info.element != 0u ||
        !base_info.arguments.empty()) {
        return false;
    }
    const auto& scope = table.scope();
    auto cur = table.type(derived).definition;
    for (unsigned depth = 0; depth < 64u && cur.token; ++depth) {
        if (cur == base_info.definition) {
            return true;
        }
        const auto& tables = scope.image(cur.image).tables();
        const auto coded = tables.column(cur.token, 3);
        if (!coded) {
            return false;
        }
        const auto tag = coded & 3u;
        if (tag == 0u || tag == 1u) {
            cur = scope.type(cur.image, (tag ? 0x01000000u : 0x02000000u) | (coded >> 2));
        } else {
            return false;
        }
    }
    return false;
}

bool clean_platform_sync_binding(const ManagedBinding& b) {
    return b.symbol && b.owner == ValueType{} &&
           !b.constrained_type && !b.receiver_type && !b.constructor &&
           !b.delegate && !b.function && b.string_length == UINT32_MAX &&
           !b.writes_receiver && !b.writes_last_argument &&
           b.numeric == ir::Numeric::None && !b.unaligned && !b.readonly_element &&
           b.transfer == ir::CallTransfer::Normal && b.vararg_start == UINT32_MAX &&
           !b.returns_typed_reference && !b.argument_frame && !b.nonzero_result &&
           !b.host_callback && !b.readonly_field && !b.readonly_receiver;
}

bool valid_platform_sync_roots(const InstantiationTable& table, const ir::ManagedSite& site) {
    if (site.source > UINT32_MAX - site.count) {
        return false;
    }
    const auto check_slot = [&](std::uint32_t slot, ValueType expected) {
        std::uint32_t matches = 0;
        for (const auto& root : site.roots) {
            if (root.slot != slot) {
                continue;
            }
            ++matches;
            if (expected.kind == Kind::Ref) {
                if (root.value.kind != Kind::Ref || root.value.readonly_byref) {
                    return false;
                }
                if (root.value.type != 0u && !derives_from(table, root.value.type, expected.type)) {
                    return false;
                }
            } else if (expected.kind == Kind::ByRef || expected.kind == Kind::Value) {
                if (!(root.value == expected) || root.value.readonly_byref) {
                    return false;
                }
            } else {
                return false;
            }
        }
        const bool needs_root = expected.kind == Kind::Ref || expected.kind == Kind::ByRef ||
                                expected.kind == Kind::Value;
        return matches == (needs_root ? 1u : 0u);
    };

    std::uint32_t index = 0;
    for (const auto& param : site.binding.parameters) {
        if (!check_slot(site.source + index, param)) {
            return false;
        }
        ++index;
    }
    return index == site.count;
}

bool permitted_wrapper_site(PlatformSyncService service, std::uint32_t caller_token,
                            std::uint32_t sink_token, std::uint32_t il_offset) {
    struct Entry {
        PlatformSyncService service;
        std::uint32_t caller;
        std::uint32_t sink;
        std::uint32_t offset;
    };
    constexpr Entry entries[] = {
        {PlatformSyncService::ProcessorNumberEx, 0x060000deu, 0x060000deu, 0x01u},
        {PlatformSyncService::ProcessorSpeedCheck, 0x0600417du, 0x0600417du, 0x06u},
        {PlatformSyncService::ProcessorCount, 0x0600058fu, 0x06000553u, 0x00u},
        {PlatformSyncService::GcGetMemoryInfo, 0x060005c8u, 0x060005c6u, 0x30u},
        {PlatformSyncService::FailContendedLockWait, 0x0600402eu, 0x0600402eu, 0x59u},
        {PlatformSyncService::FailContendedLockWait, 0x06004033u, 0x06004033u, 0x00u},
        {PlatformSyncService::EmptyEnvironmentVariable, 0x0600058au, 0x0600058au, 0x01u},
        {PlatformSyncService::EmptyEnvironmentVariable, 0x0600058bu, 0x0600058bu, 0x01u},
        {PlatformSyncService::ThrowLockRecursion, 0x0600402eu, 0x0600232du, 0x44u},
        {PlatformSyncService::ThrowLockExitUnowned, 0x0600402au, 0x060024aau, 0x2cu},
        {PlatformSyncService::ThrowLockExitUnowned, 0x0600402bu, 0x060024aau, 0x0fu},
        {PlatformSyncService::ThrowIfNullPlatformArg, 0x06000559u, 0x06000c99u, 0x06u},
        {PlatformSyncService::ThrowIfNullPlatformArg, 0x060005e8u, 0x06000c99u, 0x06u},
        {PlatformSyncService::ThrowIfNullPlatformArg, 0x060005eau, 0x06000c99u, 0x06u},
        {PlatformSyncService::ThrowArrayPoolNull, 0x06003a17u, 0x06002473u, 0x04u},
        {PlatformSyncService::ThrowArrayPoolNotFromPool, 0x06003a17u, 0x06002127u, 0x42u},
        {PlatformSyncService::ThrowIfNegativeInt32, 0x06003a16u, 0x06000cb1u, 0xc0u},
        {PlatformSyncService::ThrowIfLessThanInt32, 0x06004026u, 0x06000cb7u, 0x07u},
        {PlatformSyncService::ThrowIfLessThanInt64, 0x06003f19u, 0x06000cb7u, 0x10u},
        {PlatformSyncService::ThrowIfGreaterThanInt64, 0x06003f19u, 0x06000cb5u, 0x21u},
        {PlatformSyncService::ThrowGcKindOutOfRange, 0x060005c8u, 0x0600213bu, 0x0du},
        {PlatformSyncService::ClearArrayPoolBuffer, 0x06003a17u, 0x06000286u, 0x32u},
        {PlatformSyncService::ClearArrayPoolBuffer, 0x06003a18u, 0x06000286u, 0x80u},
        {PlatformSyncService::ThrowMathMinMaxUInt32, 0x0600065cu, 0x06000693u, 0x06u},
        {PlatformSyncService::ThrowDestinationTooShort, 0x060009b8u, 0x0600244bu, 0x29u},
        {PlatformSyncService::ThrowDestinationTooShort, 0x06001ce5u, 0x0600244bu, 0x29u},
        {PlatformSyncService::ThrowDestinationTooShort, 0x06001e86u, 0x0600244bu, 0x29u},
        {PlatformSyncService::ThrowIfNullPlatformArg, 0x06000f20u, 0x06000c99u, 0x06u},
        {PlatformSyncService::ThrowNeedSingleChar, 0x06000f20u, 0x06002208u, 0x14u},
        {PlatformSyncService::ThrowIfNullPlatformArg, 0x06003e2eu, 0x06000c99u, 0x02u},
        {PlatformSyncService::ThrowArgumentResource, 0x06003e36u, 0x06003e37u, 0x04u},
        {PlatformSyncService::ThrowIfNullPlatformArg, 0x06003e36u, 0x06000c99u, 0x0bu},
        {PlatformSyncService::ThrowIfNullPlatformArg, 0x06003e3bu, 0x06000c99u, 0x02u},
        {PlatformSyncService::ThrowArrayPoolNull, 0x06008231u, 0x06002473u, 0x09u},
        {PlatformSyncService::ThrowArgumentResource, 0x06008231u, 0x0600246fu, 0x34u},
        {PlatformSyncService::ThrowInvalidOperation, 0x06000ccbu, 0x06002494u, 0x01u},
        {PlatformSyncService::ThrowInvalidOperation, 0x06000cd0u, 0x06002494u, 0x01u},
        {PlatformSyncService::ThrowInvalidOperation, 0x06008248u, 0x06002496u, 0x09u},
        {PlatformSyncService::ThrowInvalidOperation, 0x06008259u, 0x06002239u, 0x08u},
        {PlatformSyncService::ThrowArgumentOutOfRangeArg, 0x06001951u, 0x06002475u, 0x0bu},
        {PlatformSyncService::ThrowArgumentOutOfRangeArg, 0x06001951u, 0x06002475u, 0x2au},
        {PlatformSyncService::ThrowOverflow, 0x060003c8u, 0x060022e7u, 0x37u},
        {PlatformSyncService::ThrowOverflow, 0x06000ef8u, 0x06000ef8u, 0x00u},
        {PlatformSyncService::ThrowOverflow, 0x06000ef9u, 0x06000ef9u, 0x00u},
        {PlatformSyncService::ThrowOverflow, 0x06000efau, 0x06000efau, 0x00u},
        {PlatformSyncService::ThrowOverflow, 0x06000efbu, 0x06000efbu, 0x00u},
        {PlatformSyncService::ThrowOverflow, 0x06000efcu, 0x06000efcu, 0x00u},
        {PlatformSyncService::ThrowOverflow, 0x06000efdu, 0x06000efdu, 0x00u},
        {PlatformSyncService::ThrowOverflow, 0x06000efeu, 0x06000efeu, 0x00u},
        {PlatformSyncService::ThrowOverflow, 0x06000effu, 0x06000effu, 0x00u},
        {PlatformSyncService::ThrowOverflow, 0x06000f00u, 0x06000f00u, 0x00u},
        {PlatformSyncService::ThrowIndexOutOfRange, 0x06002449u, 0x06002449u, 0x00u},
        {PlatformSyncService::ThrowArgumentOutOfRangeArg, 0x0600244au, 0x0600244au, 0x00u},
        {PlatformSyncService::FailCustomFormatter, 0x060082c7u, 0x060082c7u, 0x00u},
    };
    for (const auto& entry : entries) {
        if (entry.service == service && entry.caller == caller_token &&
            entry.sink == sink_token && entry.offset == il_offset) {
            return true;
        }
    }
    return false;
}

FieldId find_field_by_token(InstantiationTable& table, TypeId owner, std::uint32_t token) {
    for (const auto id : table.instance_fields(owner)) {
        if (table.field(id).definition.token == token) {
            return id;
        }
    }
    throw Failure{Error::ResolutionFailed, "Missing expected CoreLib platform/sync field",
                  unknown_offset, unknown_offset, token};
}

FieldId find_field_by_name(InstantiationTable& table, TypeId owner, std::string_view name) {
    const auto& scope = table.scope();
    for (const auto id : table.instance_fields(owner)) {
        const auto def = table.field(id).definition;
        const auto& rows = scope.image(def.image).tables();
        if (rows.string(rows.column(def.token, 1)) == name) {
            return id;
        }
    }
    throw Failure{Error::ResolutionFailed, "Missing expected CoreLib field"};
}

struct BoxedActual {
    enum class Kind { None, I32, I64 } kind = Kind::None;
    std::uint64_t bits = 0;
};

void append_ascii_as_utf16(std::vector<std::uint8_t>& dst, std::string_view ascii) {
    dst.reserve(dst.size() + ascii.size() * 2u);
    for (const char ch : ascii) {
        dst.push_back(static_cast<std::uint8_t>(ch));
        dst.push_back(0u);
    }
}

void append_i64_ascii(std::string& out, std::int64_t value) {
    std::uint64_t mag = 0;
    if (value < 0) {
        out.push_back('-');
        mag = static_cast<std::uint64_t>(-(value + 1)) + 1u;
    } else {
        mag = static_cast<std::uint64_t>(value);
    }
    char buf[24];
    std::size_t n = 0;
    do {
        buf[n++] = static_cast<char>('0' + (mag % 10u));
        mag /= 10u;
    } while (mag != 0u);
    while (n > 0u) {
        out.push_back(buf[--n]);
    }
}

void append_u64_ascii(std::string& out, std::uint64_t value) {
    char buf[24];
    std::size_t n = 0;
    do {
        buf[n++] = static_cast<char>('0' + (value % 10u));
        value /= 10u;
    } while (value != 0u);
    while (n > 0u) {
        out.push_back(buf[--n]);
    }
}

std::vector<std::uint8_t> format_param_oor_utf16(vm::ManagedHeap& heap, TypeId str_type,
                                                 gc::ObjectRef param_ref,
                                                 std::string_view suffix_ascii) {
    std::vector<std::uint8_t> utf16;
    if (param_ref.address) {
        if (heap.type_id(param_ref) != str_type) {
            throw Failure{Error::BadArgument, "Expected System.String for _paramName"};
        }
        const auto units = vm::ManagedAccess::string_units(heap.heap(), param_ref);
        const std::uint32_t bytes = units.size_bytes();
        if (bytes <= 1024u && bytes > 0u) {
            const auto raw = heap.heap().data(param_ref);
            const auto* ptr = raw.data + units.offset_bytes();
            utf16.insert(utf16.end(), ptr, ptr + bytes);
        }
    }
    append_ascii_as_utf16(utf16, suffix_ascii);
    return utf16;
}

gc::ObjectRef allocate_ascii_string(vm::ManagedHeap& heap, TypeId str_type,
                                    std::string_view ascii) {
    std::vector<std::uint8_t> utf16;
    append_ascii_as_utf16(utf16, ascii);
    return heap.allocate_string(
        str_type, {utf16.data(), static_cast<std::uint32_t>(utf16.size())});
}

void raise_managed_exception_utf16(PlatformSyncCallContext& call, const PlatformSyncLayouts& pl,
                                   TypeId ex_type, std::uint32_t hresult,
                                   Bytes message_utf16,
                                   gc::ObjectRef param_name_ref = {},
                                   bool is_arg_exception = false,
                                   std::string_view param_name_literal = {},
                                   BoxedActual actual = {}) {
    auto& heap = call.heap;
    if (is_arg_exception && param_name_ref.address &&
        heap.type_id(param_name_ref) != pl.string_type) {
        throw Failure{Error::BadArgument, "Expected System.String for _paramName"};
    }
    const bool need_msg = message_utf16.size > 0u;
    const bool need_lit_param =
        is_arg_exception && !param_name_ref.address && !param_name_literal.empty();
    const bool need_actual = actual.kind != BoxedActual::Kind::None;
    const TypeId actual_type = actual.kind == BoxedActual::Kind::I32 ? pl.int32_type : pl.int64_type;

    PlatformSyncCallContext::AllocItem batch[4];
    std::size_t batch_count = 0u;
    if (need_msg) {
        batch[batch_count++] = {pl.string_type, message_utf16.size / 2u};
    }
    if (need_lit_param) {
        batch[batch_count++] = {pl.string_type,
                                static_cast<std::uint32_t>(param_name_literal.size())};
    }
    if (need_actual) {
        batch[batch_count++] = {actual_type, 0u};
    }
    batch[batch_count++] = {ex_type, 0u};

    if (call.before_alloc_batch) {
        call.before_alloc_batch(call.alloc_ctx, batch, batch_count);
    } else if (call.before_alloc) {
        call.before_alloc(call.alloc_ctx, ex_type, 0u);
    }
    // Allocate message string, optional literal ParamName string, optional boxed
    // _actualValue, and exception object back-to-back with zero GC stops between
    // them so no unrooted temporary can be swept.
    gc::ObjectRef msg_obj{};
    if (need_msg) {
        msg_obj = heap.allocate_string(pl.string_type, message_utf16);
    }
    gc::ObjectRef resolved_param = param_name_ref;
    if (need_lit_param) {
        resolved_param = allocate_ascii_string(heap, pl.string_type, param_name_literal);
    }
    if (is_arg_exception && resolved_param.address &&
        heap.type_id(resolved_param) != pl.string_type) {
        throw Failure{Error::BadArgument, "Expected System.String for _paramName"};
    }
    gc::ObjectRef actual_obj{};
    if (need_actual) {
        actual_obj = heap.allocate(actual_type);
        const std::uint32_t box_size = actual.kind == BoxedActual::Kind::I32 ? 4u : 8u;
        vm::ManagedAccess::payload(heap.heap(), actual_obj)
            .slice(0u, box_size)
            .store_bits(actual.bits);
    }
    const auto ex = heap.allocate(ex_type);
    const auto data = vm::ManagedAccess::payload(heap.heap(), ex);
    data.slice(pl.ex_hresult, 4u).store_bits(hresult);
    data.slice(pl.ex_xcode, 4u).store_bits(0xe0434352u);
    if (msg_obj.address) {
        data.slice(pl.ex_message, pl.ref_bytes).store_reference(msg_obj);
    }
    if (is_arg_exception && resolved_param.address) {
        data.slice(pl.arg_ex_param_name, pl.ref_bytes).store_reference(resolved_param);
    }
    if (actual_obj.address) {
        data.slice(pl.arg_oor_actual_value, pl.ref_bytes).store_reference(actual_obj);
    }
    call.wrote_heap = true;
    call.thrown_address = ex.address;
    call.thrown_generation = ex.generation;
}

void raise_managed_exception(PlatformSyncCallContext& call, const PlatformSyncLayouts& pl,
                             TypeId ex_type, std::uint32_t hresult,
                             std::string_view message = {},
                             gc::ObjectRef param_name_ref = {},
                             bool is_arg_exception = false,
                             std::string_view param_name_literal = {},
                             BoxedActual actual = {}) {
    std::vector<std::uint8_t> utf16;
    if (!message.empty()) {
        append_ascii_as_utf16(utf16, message);
    }
    raise_managed_exception_utf16(
        call, pl, ex_type, hresult,
        {utf16.data(), static_cast<std::uint32_t>(utf16.size())},
        param_name_ref, is_arg_exception, param_name_literal, actual);
}

}  // namespace

std::optional<ManagedBinding> PlatformSyncWrapperProof::binding(ManagedOp op, std::uint32_t token,
                                                                std::uint32_t offset) const {
    for (const auto& entry : bindings) {
        if (entry.op == op && entry.token == token && entry.offset == offset) {
            return entry.binding;
        }
    }
    return std::nullopt;
}

const PlatformSyncServiceDescriptor& describe_platform_sync_service(
    PlatformSyncService service) noexcept {
    const auto index = static_cast<std::size_t>(service);
    if (index >= sizeof(descriptors) / sizeof(descriptors[0])) {
        return descriptors[0];
    }
    return descriptors[index];
}

bool is_empty_environment_variable_method(const BindingScope& scope, Definition def) {
    if ((def.token != 0x0600058au && def.token != 0x0600058bu) ||
        !authenticated_corelib(scope, def.image)) {
        return false;
    }
    return matches_wrapper_token(scope.image(def.image), def.token);
}

std::optional<TypeId> platform_sync_out_referent(const InstantiationTable& table,
                                                 MethodId target) {
    if (!target) {
        return std::nullopt;
    }
    const auto& method = table.method(target);
    const auto def = method.definition;
    const auto& scope = table.scope();
    if (def.token != 0x060000deu || !authenticated_corelib(scope, def.image) ||
        !(method.flags & 0x10u) || method.vararg || !method.arguments.empty() ||
        !table.type(method.owner).arguments.empty() || method.parameters.size() != 1u ||
        table.type(method.result).element != 0x09u) {
        return std::nullopt;
    }
    const auto& p0 = table.type(method.parameters[0]);
    if (p0.element != 0x10u || p0.arguments.size() != 1u) {
        return std::nullopt;
    }
    const auto referent = p0.arguments.front();
    const auto& rt = table.type(referent);
    if (rt.element != 0u || !rt.arguments.empty() ||
        rt.definition != Definition{def.image, 0x0200002eu}) {
        return std::nullopt;
    }
    if (!matches_wrapper_token(scope.image(def.image), def.token)) {
        return std::nullopt;
    }
    return referent;
}

PlatformSyncService classify_platform_sync_service_at(const BindingScope& scope,
                                                      Definition caller,
                                                      Definition target) {
    const auto core = scope.core_library();
    if (!core || target.image != *core || !authenticated_corelib(scope, *core)) {
        return PlatformSyncService::None;
    }
    const auto& image = scope.image(*core);
    if (target.token == 0x06000548u) {
        return matches_direct_target(image, target.token,
                                     PlatformSyncService::CurrentManagedThreadId)
                   ? PlatformSyncService::CurrentManagedThreadId
                   : PlatformSyncService::None;
    }
    if (caller.image != *core) {
        return PlatformSyncService::None;
    }
    if (target.token == 0x06000553u && caller.token == 0x0600058fu) {
        if (matches_simple_wrapper(image, 0x0600058fu, 0x0200008eu, 0x1891u, 0x0000u,
                                   ".cctor", "000001", 0u, {}, il_0600058f) &&
            matches_direct_target(image, target.token, PlatformSyncService::ProcessorCount)) {
            return PlatformSyncService::ProcessorCount;
        }
        return PlatformSyncService::None;
    }
    if (target.token == 0x060005c6u && caller.token == 0x060005c8u) {
        if (matches_wrapper_token(image, 0x060005c8u) &&
            matches_direct_target(image, target.token, PlatformSyncService::GcGetMemoryInfo)) {
            return PlatformSyncService::GcGetMemoryInfo;
        }
        return PlatformSyncService::None;
    }
    return PlatformSyncService::None;
}

std::optional<PlatformSyncWrapperProof> prove_platform_sync_wrapper(InstantiationTable& table,
                                                                    MethodId caller) {
    if (!caller) {
        return std::nullopt;
    }
    const auto& method = table.method(caller);
    const auto def = method.definition;
    const auto& scope = table.scope();
    const auto& owner_type = table.type(method.owner);
    const bool is_generic_method_wrapper = def.token == 0x060082c7u;
    if ((is_generic_method_wrapper ? method.arguments.size() != 1u : !method.arguments.empty()) ||
        owner_type.open_definition || !authenticated_corelib(scope, def.image)) {
        return std::nullopt;
    }
    const std::uint32_t expected_generic_owner =
        (def.token == 0x06003a16u || def.token == 0x06003a17u || def.token == 0x06003a18u)
            ? 0x0200031eu
        : (def.token == 0x06000cd0u) ? 0x020000fdu
        : (def.token == 0x06001ce5u) ? 0x020001c0u
        : (def.token == 0x06001e86u) ? 0x020001c7u
        : (def.token == 0x06008231u) ? 0x02000744u
        : (def.token == 0x06008248u) ? 0x02000746u
        : (def.token == 0x06008259u) ? 0x02000748u
                                     : 0u;
    const std::size_t expected_owner_arity =
        (expected_generic_owner == 0x02000744u || expected_generic_owner == 0x02000746u ||
         expected_generic_owner == 0x02000748u)
            ? 2u
        : (expected_generic_owner != 0u) ? 1u
                                         : 0u;
    if (expected_generic_owner != 0u) {
        if (owner_type.arguments.size() != expected_owner_arity ||
            owner_type.definition != Definition{def.image, expected_generic_owner}) {
            return std::nullopt;
        }
    } else if (!owner_type.arguments.empty()) {
        return std::nullopt;
    }
    const auto& image = scope.image(def.image);
    if (!matches_wrapper_token(image, def.token)) {
        return std::nullopt;
    }

    const auto obj_id = table.primitive(0x1cu);
    const auto str_id = table.primitive(0x0eu);
    const auto bool_id = table.primitive(0x02u);
    const auto i32_id = table.primitive(0x08u);
    const auto u32_id = table.primitive(0x09u);
    const auto i64_id = table.primitive(0x0au);

    const ValueType obj_v{Kind::Ref, obj_id};
    const ValueType str_v{Kind::Ref, str_id};
    const ValueType bool_v{Kind::I32, bool_id};
    const ValueType i32_v{Kind::I32, i32_id};
    const ValueType u32_v{Kind::I32, u32_id};
    const ValueType i64_v{Kind::I64, i64_id};

    switch (def.token) {
    case 0x060000deu: {
        // Interop+Kernel32::GetCurrentProcessorNumberEx(out PROCESSOR_NUMBER):
        // Eliminate pinned local and P/Invoke; project to single checked call.
        const auto& param0 = table.type(method.parameters.at(0));
        if (param0.element != 0x10u || param0.arguments.size() != 1u) {
            return std::nullopt;
        }
        PlatformSyncWrapperProof proof;
        proof.replace_locals = true;
        proof.min_max_stack = 1u;
        proof.code.push_back(0x02u);  // ldarg.0
        append_call_ret(proof.code, def.token);
        ManagedBinding b{};
        b.symbol = caller;
        b.service = platform_sync_service_tag(PlatformSyncService::ProcessorNumberEx);
        b.parameters = {{Kind::ByRef, param0.arguments.front()}};
        b.value = u32_v;
        proof.bindings.push_back({ManagedOp::Call, 0x01u, def.token, std::move(b)});
        return proof;
    }

    case 0x0600417du: {
        // ProcessorIdCache::ProcessorNumberSpeedCheck():
        // Eliminate non-deterministic Stopwatch microbenchmark loop. Store 0
        // into s_processorIdRefreshRate (0x04000d94) via normal managed
        // StoreStatic, then call ProcessorSpeedCheck returning true.
        PlatformSyncWrapperProof proof;
        proof.replace_locals = true;
        proof.min_max_stack = 1u;
        proof.code.push_back(0x16u);  // ldc.i4.0
        proof.code.push_back(0x80u);  // stsfld 0x04000d94 (s_processorIdRefreshRate)
        append_u32_le(proof.code, 0x04000d94u);
        append_call_ret(proof.code, def.token);  // call @ offset 0x06
        ManagedBinding b{};
        b.symbol = caller;
        b.service = platform_sync_service_tag(PlatformSyncService::ProcessorSpeedCheck);
        b.value = bool_v;
        proof.bindings.push_back({ManagedOp::Call, 0x06u, def.token, std::move(b)});
        return proof;
    }

    case 0x060005c8u: {
        // GC::GetGCMemoryInfo(GCKind): keep original bounds check, allocation,
        // and GC::GetMemoryInfo call verbatim; project only the cold SR throw
        // at IL_000d..0x28 so dynamic GCKind still raises ArgumentOutOfRangeException.
        const auto body = image.body(def.token);
        PlatformSyncWrapperProof proof;
        proof.code.assign(body.il.data, body.il.data + body.il.size);
        for (std::uint32_t i = 0x12u; i <= 0x26u; ++i) {
            proof.code[i] = 0x00u;  // nop
        }
        proof.code[0x27u] = 0x14u;  // ldnull (before original throw @ 0x28)
        ManagedBinding b{};
        b.symbol = table.bind_method(caller, 0x0600213bu);
        b.service = platform_sync_service_tag(PlatformSyncService::ThrowGcKindOutOfRange);
        b.parameters = {str_v};
        proof.bindings.push_back({ManagedOp::Call, 0x0du, 0x0600213bu, std::move(b)});
        return proof;
    }

    case 0x0600402eu: {
        // System.Threading.Lock::TryEnterSlow(int32, ThreadId):
        // Preserve 100% of non-blocking prefix (IL_0000..0058: [ThreadStatic]
        // ThreadId init, State::TryLock, same-thread reentrancy & uint32
        // overflow, timeoutMs == 0 returning ThreadId(0)) and acquire-success
        // tail (IL_0135..0143 relocated to IL_0060..006e). Replace only:
        //  - local[7] (newCount) -> local[0] (uint32), dropping all spin/wait
        //    & ThreadBlockingInfo raw-pointer locals and EH regions;
        //  - cold IL_0044 SR::get_Lock_Enter_LockRecursionException ->
        //    ThrowLockRecursion (authentic LockRecursionException);
        //  - blocking contended tail (IL_0059..028d) -> FailContendedLockWait.
        const auto body = image.body(def.token);
        PlatformSyncWrapperProof proof;
        proof.replace_locals = true;
        proof.strip_regions = true;
        proof.min_max_stack = 3u;
        proof.locals = {u32_id};
        proof.code.reserve(0x6fu);
        proof.code.insert(proof.code.end(), body.il.data, body.il.data + 0x59u);
        // Retarget br IL_0135 (at IL_0018, next = 0x1d) -> IL_0060 (+0x43).
        proof.code[0x19u] = 0x43u;
        proof.code[0x1au] = 0x00u;
        proof.code[0x1bu] = 0x00u;
        proof.code[0x1cu] = 0x00u;
        // Remap local 7 (newCount: uint32) -> local 0 without shifting offsets.
        proof.code[0x34u] = 0x0au;  // stloc.0
        proof.code[0x35u] = 0x00u;  // nop
        proof.code[0x36u] = 0x06u;  // ldloc.0
        proof.code[0x37u] = 0x00u;  // nop
        proof.code[0x3bu] = 0x06u;  // ldloc.0
        proof.code[0x3cu] = 0x00u;  // nop
        // IL_0044: keep call 0x0600232d (bound to ThrowLockRecursion), nop
        // IL_0049..0x4c, ldnull @ 0x4d, original throw @ 0x4e.
        proof.code[0x49u] = 0x00u;
        proof.code[0x4au] = 0x00u;
        proof.code[0x4bu] = 0x00u;
        proof.code[0x4cu] = 0x00u;
        proof.code[0x4du] = 0x14u;  // ldnull
        // IL_0059: call 0x0600402e (FailContendedLockWait); ldnull; throw.
        proof.code.push_back(0x28u);
        append_u32_le(proof.code, def.token);
        proof.code.push_back(0x14u);  // ldnull
        proof.code.push_back(0x7au);  // throw
        // IL_0060..0x6e: verbatim original IL_0135..IL_0143 (15 bytes).
        proof.code.insert(proof.code.end(), body.il.data + 0x135u, body.il.data + 0x144u);
        {
            ManagedBinding b{};
            b.symbol = table.bind_method(caller, 0x0600232du);
            b.service = platform_sync_service_tag(PlatformSyncService::ThrowLockRecursion);
            proof.bindings.push_back({ManagedOp::Call, 0x44u, 0x0600232du, std::move(b)});
        }
        {
            ManagedBinding b{};
            b.symbol = caller;
            b.service = platform_sync_service_tag(PlatformSyncService::FailContendedLockWait);
            proof.bindings.push_back({ManagedOp::Call, 0x59u, def.token, std::move(b)});
        }
        return proof;
    }

    case 0x06004033u: {
        // System.Threading.Lock::SignalWaiterIfNecessary(State):
        // Unreachable without blocking waiters; fail closed if ever entered.
        PlatformSyncWrapperProof proof;
        proof.replace_locals = true;
        proof.min_max_stack = 1u;
        append_call_ret(proof.code, def.token);
        ManagedBinding b{};
        b.symbol = caller;
        b.service = platform_sync_service_tag(PlatformSyncService::FailContendedLockWait);
        proof.bindings.push_back({ManagedOp::Call, 0x00u, def.token, std::move(b)});
        return proof;
    }

    case 0x0600402au:
    case 0x0600402bu: {
        // System.Threading.Lock::Exit() and Lock::Exit(ThreadId):
        // Keep 100% original IL; project only the cold 0x060024aa throw call.
        const auto body = image.body(def.token);
        PlatformSyncWrapperProof proof;
        proof.code.assign(body.il.data, body.il.data + body.il.size);
        const std::uint32_t off = def.token == 0x0600402au ? 0x2cu : 0x0fu;
        ManagedBinding b{};
        b.symbol = table.bind_method(caller, 0x060024aau);
        b.service = platform_sync_service_tag(PlatformSyncService::ThrowLockExitUnowned);
        proof.bindings.push_back({ManagedOp::Call, off, 0x060024aau, std::move(b)});
        return proof;
    }

    case 0x06004026u: {
        // System.Threading.Lock::TryEnter(int32):
        // Keep 100% original IL; project only the cold IL_0007 ThrowIfLessThan<int32>.
        const auto body = image.body(def.token);
        PlatformSyncWrapperProof proof;
        proof.code.assign(body.il.data, body.il.data + body.il.size);
        ManagedBinding b{};
        b.symbol = table.bind_method(caller, 0x2b000034u);
        b.service = platform_sync_service_tag(PlatformSyncService::ThrowIfLessThanInt32);
        b.parameters = {i32_v, i32_v, str_v};
        proof.bindings.push_back({ManagedOp::Call, 0x07u, 0x2b000034u, std::move(b)});
        return proof;
    }

    case 0x06003f19u: {
        // System.Threading.WaitHandle::ToTimeoutMilliseconds(TimeSpan):
        // Keep 100% original IL; project only cold IL_0010 ThrowIfLessThan<int64>
        // and IL_0021 ThrowIfGreaterThan<int64>.
        const auto body = image.body(def.token);
        PlatformSyncWrapperProof proof;
        proof.code.assign(body.il.data, body.il.data + body.il.size);
        {
            ManagedBinding b{};
            b.symbol = table.bind_method(caller, 0x2b000a7du);
            b.service = platform_sync_service_tag(PlatformSyncService::ThrowIfLessThanInt64);
            b.parameters = {i64_v, i64_v, str_v};
            proof.bindings.push_back({ManagedOp::Call, 0x10u, 0x2b000a7du, std::move(b)});
        }
        {
            ManagedBinding b{};
            b.symbol = table.bind_method(caller, 0x2b00016fu);
            b.service = platform_sync_service_tag(PlatformSyncService::ThrowIfGreaterThanInt64);
            b.parameters = {i64_v, i64_v, str_v};
            proof.bindings.push_back({ManagedOp::Call, 0x21u, 0x2b00016fu, std::move(b)});
        }
        return proof;
    }

    case 0x06000559u: {
        // System.Environment::GetEnvironmentVariable(string):
        // Keep 100% original IL; project only cold IL_0006 ArgumentNullException::ThrowIfNull.
        const auto body = image.body(def.token);
        PlatformSyncWrapperProof proof;
        proof.code.assign(body.il.data, body.il.data + body.il.size);
        ManagedBinding b{};
        b.symbol = table.bind_method(caller, 0x06000c99u);
        b.service = platform_sync_service_tag(PlatformSyncService::ThrowIfNullPlatformArg);
        b.parameters = {obj_v, str_v};
        proof.bindings.push_back({ManagedOp::Call, 0x06u, 0x06000c99u, std::move(b)});
        return proof;
    }

    case 0x0600058au:
    case 0x0600058bu: {
        // System.Environment::GetEnvironmentVariableCore & _NoArrayPool:
        // Zero-leakage read-only empty environment returning null (0 OS calls).
        PlatformSyncWrapperProof proof;
        proof.replace_locals = true;
        proof.min_max_stack = 1u;
        proof.code.push_back(0x02u);  // ldarg.0
        append_call_ret(proof.code, def.token);
        ManagedBinding b{};
        b.symbol = caller;
        b.service = platform_sync_service_tag(PlatformSyncService::EmptyEnvironmentVariable);
        b.parameters = {str_v};
        b.value = str_v;
        proof.bindings.push_back({ManagedOp::Call, 0x01u, def.token, std::move(b)});
        return proof;
    }

    case 0x06003a16u: {
        // System.Buffers.SharedArrayPool<T>::Rent(int32):
        // Keep 100% original IL; project only cold IL_00c0 ThrowIfNegative<int32>.
        const auto body = image.body(def.token);
        PlatformSyncWrapperProof proof;
        proof.code.assign(body.il.data, body.il.data + body.il.size);
        ManagedBinding b{};
        b.symbol = table.bind_method(caller, 0x2b000032u);
        b.service = platform_sync_service_tag(PlatformSyncService::ThrowIfNegativeInt32);
        b.parameters = {i32_v, str_v};
        proof.bindings.push_back({ManagedOp::Call, 0xc0u, 0x2b000032u, std::move(b)});
        return proof;
    }

    case 0x06003a17u: {
        // System.Buffers.SharedArrayPool<T>::Return(T[], bool):
        // Keep all pool/partition/TLS/tracing IL verbatim; project only cold
        // IL_0004 ThrowArgumentNullException and IL_0042..0x51 BufferNotFromPool.
        const auto body = image.body(def.token);
        PlatformSyncWrapperProof proof;
        proof.code.assign(body.il.data, body.il.data + body.il.size);
        for (std::uint32_t i = 0x47u; i <= 0x4fu; ++i) {
            proof.code[i] = 0x00u;  // nop
        }
        proof.code[0x50u] = 0x14u;  // ldnull (before original throw @ 0x51)
        {
            const auto throw_null = table.bind_method(caller, 0x06002473u);
            ManagedBinding b{};
            b.symbol = throw_null;
            b.service = platform_sync_service_tag(PlatformSyncService::ThrowArrayPoolNull);
            b.parameters = {{Kind::I32, table.method(throw_null).parameters.at(0)}};
            proof.bindings.push_back({ManagedOp::Call, 0x04u, 0x06002473u, std::move(b)});
        }
        {
            ManagedBinding b{};
            b.symbol = table.bind_method(caller, 0x06000286u);
            b.service = platform_sync_service_tag(PlatformSyncService::ClearArrayPoolBuffer);
            b.parameters = {ValueType{Kind::Ref, table.szarray(owner_type.arguments.front())}};
            proof.bindings.push_back({ManagedOp::Call, 0x32u, 0x06000286u, std::move(b)});
        }
        {
            ManagedBinding b{};
            b.symbol = table.bind_method(caller, 0x06002127u);
            b.service = platform_sync_service_tag(PlatformSyncService::ThrowArrayPoolNotFromPool);
            proof.bindings.push_back({ManagedOp::Call, 0x42u, 0x06002127u, std::move(b)});
        }
        return proof;
    }

    case 0x06003a18u: {
        // System.Buffers.SharedArrayPool<T>::Trim():
        // Keep all 529 bytes & 3 finally clauses verbatim; bind only 0x06000286@0x80
        // (Array.Clear(SharedArrayPoolThreadLocalArray[])).
        const auto body = image.body(def.token);
        PlatformSyncWrapperProof proof;
        proof.code.assign(body.il.data, body.il.data + body.il.size);
        const auto mod = table.module_type(def.image);
        const auto tls_elem = table.bind_type_in(mod, 0x02000320u);
        ManagedBinding b{};
        b.symbol = table.bind_method(caller, 0x06000286u);
        b.service = platform_sync_service_tag(PlatformSyncService::ClearArrayPoolBuffer);
        b.parameters = {ValueType{Kind::Ref, table.szarray(tls_elem)}};
        proof.bindings.push_back({ManagedOp::Call, 0x80u, 0x06000286u, std::move(b)});
        return proof;
    }

    case 0x0600065cu: {
        // System.Math::Clamp(uint, uint, uint):
        // Keep all 25 bytes verbatim; bind only cold 0x2b000181@0x06 ThrowMinMaxException<uint>.
        const auto body = image.body(def.token);
        PlatformSyncWrapperProof proof;
        proof.code.assign(body.il.data, body.il.data + body.il.size);
        ManagedBinding b{};
        b.symbol = table.bind_method(caller, 0x2b000181u);
        b.service = platform_sync_service_tag(PlatformSyncService::ThrowMathMinMaxUInt32);
        b.parameters = {u32_v, u32_v};
        proof.bindings.push_back({ManagedOp::Call, 0x06u, 0x2b000181u, std::move(b)});
        return proof;
    }

    case 0x060009b8u:
    case 0x06001ce5u:
    case 0x06001e86u: {
        // String/ReadOnlySpan<T>/Span<T>::CopyTo(Span<T>):
        // Keep all 47 bytes verbatim; bind only cold 0x0600244b@0x29 ThrowArgumentException_DestinationTooShort.
        const auto body = image.body(def.token);
        PlatformSyncWrapperProof proof;
        proof.code.assign(body.il.data, body.il.data + body.il.size);
        ManagedBinding b{};
        b.symbol = table.bind_method(caller, 0x0600244bu);
        b.service = platform_sync_service_tag(PlatformSyncService::ThrowDestinationTooShort);
        proof.bindings.push_back({ManagedOp::Call, 0x29u, 0x0600244bu, std::move(b)});
        return proof;
    }

    case 0x06000f20u: {
        // System.Convert::ToChar(string, IFormatProvider):
        // Keep null/length/index logic verbatim; bind cold 0x06000c99@0x06 (ANE)
        // and 0x06002208@0x14 (FormatException "String must be exactly one character long.").
        const auto body = image.body(def.token);
        PlatformSyncWrapperProof proof;
        proof.code.assign(body.il.data, body.il.data + body.il.size);
        for (std::uint32_t i = 0x19u; i <= 0x1cu; ++i) {
            proof.code[i] = 0x00u;  // nop
        }
        proof.code[0x1du] = 0x14u;  // ldnull (before original throw @ 0x1e)
        {
            ManagedBinding b{};
            b.symbol = table.bind_method(caller, 0x06000c99u);
            b.service = platform_sync_service_tag(PlatformSyncService::ThrowIfNullPlatformArg);
            b.parameters = {obj_v, str_v};
            proof.bindings.push_back({ManagedOp::Call, 0x06u, 0x06000c99u, std::move(b)});
        }
        {
            ManagedBinding b{};
            b.symbol = table.bind_method(caller, 0x06002208u);
            b.service = platform_sync_service_tag(PlatformSyncService::ThrowNeedSingleChar);
            proof.bindings.push_back({ManagedOp::Call, 0x14u, 0x06002208u, std::move(b)});
        }
        return proof;
    }

    case 0x06003e2eu:
    case 0x06003e3bu: {
        // Monitor::Enter(object) & Monitor::Exit(object):
        // Keep all Monitor fast/slow paths verbatim; bind only cold 0x06000c99@0x02 ThrowIfNull.
        const auto body = image.body(def.token);
        PlatformSyncWrapperProof proof;
        proof.code.assign(body.il.data, body.il.data + body.il.size);
        ManagedBinding b{};
        b.symbol = table.bind_method(caller, 0x06000c99u);
        b.service = platform_sync_service_tag(PlatformSyncService::ThrowIfNullPlatformArg);
        b.parameters = {obj_v, str_v};
        proof.bindings.push_back({ManagedOp::Call, 0x02u, 0x06000c99u, std::move(b)});
        return proof;
    }

    case 0x06003e36u: {
        // Monitor::Enter(object, ref bool):
        // Keep all Monitor fast/slow paths & lockTaken store verbatim; bind cold
        // 0x06003e37@0x04 ThrowLockTakenException and 0x06000c99@0x0b ThrowIfNull.
        const auto body = image.body(def.token);
        PlatformSyncWrapperProof proof;
        proof.code.assign(body.il.data, body.il.data + body.il.size);
        {
            ManagedBinding b{};
            b.symbol = table.bind_method(caller, 0x06003e37u);
            b.service = platform_sync_service_tag(PlatformSyncService::ThrowArgumentResource);
            proof.bindings.push_back({ManagedOp::Call, 0x04u, 0x06003e37u, std::move(b)});
        }
        {
            ManagedBinding b{};
            b.symbol = table.bind_method(caller, 0x06000c99u);
            b.service = platform_sync_service_tag(PlatformSyncService::ThrowIfNullPlatformArg);
            b.parameters = {obj_v, str_v};
            proof.bindings.push_back({ManagedOp::Call, 0x0bu, 0x06000c99u, std::move(b)});
        }
        return proof;
    }

    case 0x06008231u: {
        // ConditionalWeakTable<TKey, TValue>::Add(TKey, TValue):
        // Keep all lock/lookup/insert/finally IL verbatim; bind cold 0x06002473@0x09 (ANE)
        // and 0x0600246f@0x34 (ArgumentException duplicate key).
        const auto body = image.body(def.token);
        PlatformSyncWrapperProof proof;
        proof.code.assign(body.il.data, body.il.data + body.il.size);
        {
            const auto throw_null = table.bind_method(caller, 0x06002473u);
            ManagedBinding b{};
            b.symbol = throw_null;
            b.service = platform_sync_service_tag(PlatformSyncService::ThrowArrayPoolNull);
            b.parameters = {{Kind::I32, table.method(throw_null).parameters.at(0)}};
            proof.bindings.push_back({ManagedOp::Call, 0x09u, 0x06002473u, std::move(b)});
        }
        {
            const auto throw_arg = table.bind_method(caller, 0x0600246fu);
            ManagedBinding b{};
            b.symbol = throw_arg;
            b.service = platform_sync_service_tag(PlatformSyncService::ThrowArgumentResource);
            b.parameters = {{Kind::I32, table.method(throw_arg).parameters.at(0)}};
            proof.bindings.push_back({ManagedOp::Call, 0x34u, 0x0600246fu, std::move(b)});
        }
        return proof;
    }

    case 0x060005e8u:
    case 0x060005eau: {
        // System.GC::SuppressFinalize / ReRegisterForFinalize:
        // Leave proof.code empty so lifetime_wrapper_'s elided IL stays active;
        // bind only cold IL_0006 ArgumentNullException::ThrowIfNull(obj, "obj").
        PlatformSyncWrapperProof proof;
        ManagedBinding b{};
        b.symbol = table.bind_method(caller, 0x06000c99u);
        b.service = platform_sync_service_tag(PlatformSyncService::ThrowIfNullPlatformArg);
        b.parameters = {obj_v, str_v};
        proof.bindings.push_back({ManagedOp::Call, 0x06u, 0x06000c99u, std::move(b)});
        return proof;
    }

    case 0x06000ccbu:
    case 0x06000cd0u: {
        // GenericEmptyEnumeratorBase / GenericEmptyEnumerator<T>::get_Current():
        // Keep all IL verbatim; bind cold 0x06002494@0x01 InvalidOperationException.
        const auto body = image.body(def.token);
        PlatformSyncWrapperProof proof;
        proof.code.assign(body.il.data, body.il.data + body.il.size);
        ManagedBinding b{};
        b.symbol = table.bind_method(caller, 0x06002494u);
        b.service = platform_sync_service_tag(PlatformSyncService::ThrowInvalidOperation);
        b.parameters = {i32_v};
        proof.bindings.push_back({ManagedOp::Call, 0x01u, 0x06002494u, std::move(b)});
        return proof;
    }

    case 0x06008248u: {
        // ConditionalWeakTable<TKey, TValue>+Enumerator::get_Current():
        // Keep all 21 bytes verbatim; bind cold 0x06002496@0x09 InvalidOperationException.
        const auto body = image.body(def.token);
        PlatformSyncWrapperProof proof;
        proof.code.assign(body.il.data, body.il.data + body.il.size);
        ManagedBinding b{};
        b.symbol = table.bind_method(caller, 0x06002496u);
        b.service = platform_sync_service_tag(PlatformSyncService::ThrowInvalidOperation);
        proof.bindings.push_back({ManagedOp::Call, 0x09u, 0x06002496u, std::move(b)});
        return proof;
    }

    case 0x06008259u: {
        // ConditionalWeakTable<TKey, TValue>+Container::VerifyIntegrity():
        // Keep _invalid check verbatim; bind cold 0x06002239@0x08 InvalidOperationException.
        const auto body = image.body(def.token);
        PlatformSyncWrapperProof proof;
        proof.code.assign(body.il.data, body.il.data + body.il.size);
        for (std::uint32_t i = 0x0du; i <= 0x10u; ++i) {
            proof.code[i] = 0x00u;  // nop
        }
        proof.code[0x11u] = 0x14u;  // ldnull (before original throw @ 0x12)
        ManagedBinding b{};
        b.symbol = table.bind_method(caller, 0x06002239u);
        b.service = platform_sync_service_tag(PlatformSyncService::ThrowInvalidOperation);
        proof.bindings.push_back({ManagedOp::Call, 0x08u, 0x06002239u, std::move(b)});
        return proof;
    }

    case 0x06001951u: {
        // System.MemoryExtensions::AsSpan(string, int, int):
        // Keep all 67 bytes verbatim; bind cold 0x06002475@0x0b & @0x2a ArgumentOutOfRangeException.
        const auto body = image.body(def.token);
        PlatformSyncWrapperProof proof;
        proof.code.assign(body.il.data, body.il.data + body.il.size);
        const auto throw_oor = table.bind_method(caller, 0x06002475u);
        const auto ea_param = ValueType{Kind::I32, table.method(throw_oor).parameters.at(0)};
        for (const std::uint32_t off : {0x0bu, 0x2au}) {
            ManagedBinding b{};
            b.symbol = throw_oor;
            b.service = platform_sync_service_tag(PlatformSyncService::ThrowArgumentOutOfRangeArg);
            b.parameters = {ea_param};
            proof.bindings.push_back({ManagedOp::Call, off, 0x06002475u, std::move(b)});
        }
        return proof;
    }

    case 0x060003c8u: {
        // System.Decimal::ToInt32(decimal):
        // Keep Truncate & range logic verbatim; bind cold 0x060022e7@0x37 OverflowException.
        const auto body = image.body(def.token);
        PlatformSyncWrapperProof proof;
        proof.code.assign(body.il.data, body.il.data + body.il.size);
        for (std::uint32_t i = 0x3cu; i <= 0x3fu; ++i) {
            proof.code[i] = 0x00u;  // nop
        }
        proof.code[0x40u] = 0x14u;  // ldnull (before original throw @ 0x41)
        ManagedBinding b{};
        b.symbol = table.bind_method(caller, 0x060022e7u);
        b.service = platform_sync_service_tag(PlatformSyncService::ThrowOverflow);
        proof.bindings.push_back({ManagedOp::Call, 0x37u, 0x060022e7u, std::move(b)});
        return proof;
    }

    case 0x06000ef8u:
    case 0x06000ef9u:
    case 0x06000efau:
    case 0x06000efbu:
    case 0x06000efcu:
    case 0x06000efdu:
    case 0x06000efeu:
    case 0x06000effu:
    case 0x06000f00u: {
        // System.Convert::Throw*OverflowException():
        // 11-byte private static overflow throw helpers; raise authentic OverflowException.
        PlatformSyncWrapperProof proof;
        proof.min_max_stack = 1u;
        proof.code.push_back(0x28u);  // call self @ 0x00
        append_u32_le(proof.code, def.token);
        proof.code.push_back(0x14u);  // ldnull
        proof.code.push_back(0x7au);  // throw
        ManagedBinding b{};
        b.symbol = caller;
        b.service = platform_sync_service_tag(PlatformSyncService::ThrowOverflow);
        proof.bindings.push_back({ManagedOp::Call, 0x00u, def.token, std::move(b)});
        return proof;
    }

    case 0x06002449u:
    case 0x0600244au: {
        // System.ThrowHelper::ThrowIndexOutOfRangeException() & ThrowArgumentOutOfRangeException():
        // 6-byte internal static throw helpers; raise authentic IOORE / AOORE.
        PlatformSyncWrapperProof proof;
        proof.min_max_stack = 1u;
        proof.code.push_back(0x28u);  // call self @ 0x00
        append_u32_le(proof.code, def.token);
        proof.code.push_back(0x14u);  // ldnull
        proof.code.push_back(0x7au);  // throw
        ManagedBinding b{};
        b.symbol = caller;
        b.service = platform_sync_service_tag(
            def.token == 0x06002449u ? PlatformSyncService::ThrowIndexOutOfRange
                                     : PlatformSyncService::ThrowArgumentOutOfRangeArg);
        proof.bindings.push_back({ManagedOp::Call, 0x00u, def.token, std::move(b)});
        return proof;
    }

    case 0x060082c7u: {
        // DefaultInterpolatedStringHandler::AppendCustomFormatter<T>(T, string):
        // Unreachable when _hasCustomFormatter == false; fail closed if entered.
        PlatformSyncWrapperProof proof;
        proof.replace_locals = true;
        proof.min_max_stack = 1u;
        append_call_ret(proof.code, def.token);
        ManagedBinding b{};
        b.symbol = caller;
        b.service = platform_sync_service_tag(PlatformSyncService::FailCustomFormatter);
        proof.bindings.push_back({ManagedOp::Call, 0x00u, def.token, std::move(b)});
        return proof;
    }

    default:
        return std::nullopt;
    }
}

bool valid_platform_sync_service_site(const InstantiationTable& table, MethodId caller,
                                      const ir::ManagedSite& site) {
    const auto service = platform_sync_service_from_tag(site.binding.service);
    if (service == PlatformSyncService::None || !caller || !site.binding.symbol ||
        site.op != ManagedOp::Call) {
        return false;
    }
    const auto& desc = describe_platform_sync_service(service);
    if (desc.default_authorized) {
        return false;
    }
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || !authenticated_corelib(scope, *core)) {
        return false;
    }
    const auto& caller_info = table.method(caller);
    const auto& sink_info = table.method(site.binding.symbol);
    const auto source = caller_info.definition;
    const auto sink = sink_info.definition;
    if (sink.image != *core || table.type(caller_info.owner).open_definition ||
        table.type(sink_info.owner).open_definition ||
        !table.type(sink_info.owner).arguments.empty()) {
        return false;
    }

    const auto& b = site.binding;
    if (!(site.result == b.value)) {
        return false;
    }
    const bool is_void = b.value.kind == Kind::Void;
    if (site.destination != (is_void ? 0u : site.source)) {
        return false;
    }
    if (!clean_platform_sync_binding(b) || site.count != b.parameters.size() ||
        !valid_platform_sync_roots(table, site)) {
        return false;
    }

    const auto& image = scope.image(*core);
    const auto is_obj = [&](ValueType v) {
        return v.kind == Kind::Ref && v.type && !v.readonly_byref &&
               table.type(v.type).element == 0x1cu;
    };
    const auto is_str = [&](ValueType v) {
        return v.kind == Kind::Ref && v.type && !v.readonly_byref &&
               table.type(v.type).element == 0x0eu;
    };
    const auto is_bool = [&](ValueType v) {
        return v.kind == Kind::I32 && v.type && !v.readonly_byref &&
               table.type(v.type).element == 0x02u;
    };
    const auto is_i32 = [&](ValueType v) {
        return v.kind == Kind::I32 && v.type && !v.readonly_byref &&
               table.type(v.type).element == 0x08u;
    };
    const auto is_u32 = [&](ValueType v) {
        return v.kind == Kind::I32 && v.type && !v.readonly_byref &&
               table.type(v.type).element == 0x09u;
    };
    const auto is_i64 = [&](ValueType v) {
        return v.kind == Kind::I64 && v.type && !v.readonly_byref &&
               table.type(v.type).element == 0x0au;
    };
    const auto is_void_v = [](ValueType v) {
        return v == ValueType{};
    };
    const auto is_core_def_ref = [&](ValueType v, std::uint32_t expected_td) {
        if (v.kind != Kind::Ref || !v.type || v.readonly_byref || !is_reference_type(table, v.type)) {
            return false;
        }
        const auto& t = table.type(v.type);
        return t.element == 0u && t.arguments.empty() &&
               t.definition == Definition{*core, expected_td};
    };
    const auto is_core_def_byref = [&](ValueType v, std::uint32_t expected_td) {
        if (v.kind != Kind::ByRef || !v.type || v.readonly_byref) {
            return false;
        }
        const auto& t = table.type(v.type);
        return t.element == 0u && t.arguments.empty() &&
               t.definition == Definition{*core, expected_td};
    };
    const auto is_core_enum_i32 = [&](ValueType v, std::uint32_t expected_td) {
        if (v.kind != Kind::I32 || !v.type || v.readonly_byref) {
            return false;
        }
        const auto& t = table.type(v.type);
        return t.element == 0u && t.arguments.empty() &&
               t.definition == Definition{*core, expected_td};
    };

    if (service == PlatformSyncService::CurrentManagedThreadId) {
        if (!sink_info.arguments.empty() ||
            !matches_direct_target(image, sink.token, service) ||
            !b.parameters.empty() || !is_i32(b.value)) {
            return false;
        }
        const auto caller_body = scope.image(source.image).body(source.token).il;
        for (const auto& ins : il::decode(caller_body)) {
            if (ins.il_offset == site.il_offset) {
                const auto tag = ins.operand >> 24;
                return ins.code == il::Code::Call && ins.prefixes.empty() &&
                       (tag == 0x06u || tag == 0x0au) &&
                       scope.method(source.image, ins.operand) == sink;
            }
        }
        return false;
    }

    const bool generic_method_caller = source.token == 0x060082c7u;
    if (source.image != *core ||
        (generic_method_caller ? caller_info.arguments.size() != 1u : !caller_info.arguments.empty()) ||
        !permitted_wrapper_site(service, source.token, sink.token, site.il_offset)) {
        return false;
    }

    const std::uint32_t expected_generic_owner =
        (source.token == 0x06003a16u || source.token == 0x06003a17u || source.token == 0x06003a18u)
            ? 0x0200031eu
        : (source.token == 0x06000cd0u) ? 0x020000fdu
        : (source.token == 0x06001ce5u) ? 0x020001c0u
        : (source.token == 0x06001e86u) ? 0x020001c7u
        : (source.token == 0x06008231u) ? 0x02000744u
        : (source.token == 0x06008248u) ? 0x02000746u
        : (source.token == 0x06008259u) ? 0x02000748u
                                        : 0u;
    const std::size_t expected_owner_arity =
        (expected_generic_owner == 0x02000744u || expected_generic_owner == 0x02000746u ||
         expected_generic_owner == 0x02000748u)
            ? 2u
        : (expected_generic_owner != 0u) ? 1u
                                         : 0u;
    if (expected_generic_owner != 0u) {
        const auto& ot = table.type(caller_info.owner);
        if (ot.arguments.size() != expected_owner_arity ||
            ot.definition != Definition{*core, expected_generic_owner}) {
            return false;
        }
    } else if (!table.type(caller_info.owner).arguments.empty()) {
        return false;
    }

    if (service == PlatformSyncService::ProcessorCount) {
        if (!sink_info.arguments.empty() ||
            !matches_simple_wrapper(image, 0x0600058fu, 0x0200008eu, 0x1891u, 0x0000u,
                                    ".cctor", "000001", 0u, {}, il_0600058f) ||
            !matches_direct_target(image, sink.token, service)) {
            return false;
        }
        return b.parameters.empty() && is_i32(b.value);
    }

    if (!matches_wrapper_token(image, source.token)) {
        return false;
    }

    if (service == PlatformSyncService::GcGetMemoryInfo) {
        return sink_info.arguments.empty() &&
               matches_direct_target(image, sink.token, service) &&
               b.parameters.size() == 2u &&
               is_core_def_ref(b.parameters[0], 0x02000143u) &&
               is_i32(b.parameters[1]) && is_void_v(b.value);
    }

    switch (service) {
    case PlatformSyncService::ProcessorNumberEx:
        return sink_info.arguments.empty() && b.parameters.size() == 1u &&
               is_core_def_byref(b.parameters[0], 0x0200002eu) && is_u32(b.value);
    case PlatformSyncService::ProcessorSpeedCheck:
        return sink_info.arguments.empty() && b.parameters.empty() && is_bool(b.value);
    case PlatformSyncService::FailContendedLockWait:
    case PlatformSyncService::ThrowLockRecursion:
    case PlatformSyncService::ThrowLockExitUnowned:
    case PlatformSyncService::ThrowArrayPoolNotFromPool:
        return sink_info.arguments.empty() && b.parameters.empty() && is_void_v(b.value);
    case PlatformSyncService::EmptyEnvironmentVariable:
        return sink_info.arguments.empty() && b.parameters.size() == 1u &&
               is_str(b.parameters[0]) && is_str(b.value);
    case PlatformSyncService::ThrowIfNullPlatformArg:
        return sink_info.arguments.empty() && b.parameters.size() == 2u &&
               is_obj(b.parameters[0]) && is_str(b.parameters[1]) && is_void_v(b.value);
    case PlatformSyncService::ThrowArrayPoolNull:
        return sink_info.arguments.empty() && b.parameters.size() == 1u &&
               is_core_enum_i32(b.parameters[0], 0x020001e4u) && is_void_v(b.value);
    case PlatformSyncService::ThrowIfNegativeInt32:
        return sink_info.arguments.size() == 1u &&
               table.type(sink_info.arguments[0]).element == 0x08u &&
               b.parameters.size() == 2u &&
               is_i32(b.parameters[0]) && is_str(b.parameters[1]) && is_void_v(b.value);
    case PlatformSyncService::ThrowIfLessThanInt32:
        return sink_info.arguments.size() == 1u &&
               table.type(sink_info.arguments[0]).element == 0x08u &&
               b.parameters.size() == 3u &&
               is_i32(b.parameters[0]) && is_i32(b.parameters[1]) &&
               is_str(b.parameters[2]) && is_void_v(b.value);
    case PlatformSyncService::ThrowIfLessThanInt64:
    case PlatformSyncService::ThrowIfGreaterThanInt64:
        return sink_info.arguments.size() == 1u &&
               table.type(sink_info.arguments[0]).element == 0x0au &&
               b.parameters.size() == 3u &&
               is_i64(b.parameters[0]) && is_i64(b.parameters[1]) &&
               is_str(b.parameters[2]) && is_void_v(b.value);
    case PlatformSyncService::ThrowGcKindOutOfRange:
        return sink_info.arguments.empty() && b.parameters.size() == 1u &&
               is_str(b.parameters[0]) && is_void_v(b.value);
    case PlatformSyncService::ClearArrayPoolBuffer: {
        const auto& ot = table.type(caller_info.owner);
        if (!sink_info.arguments.empty() || ot.arguments.size() != 1u ||
            b.parameters.size() != 1u || !is_void_v(b.value)) {
            return false;
        }
        const auto& p0 = b.parameters[0];
        if (p0.kind != Kind::Ref || !p0.type || p0.readonly_byref) {
            return false;
        }
        const auto& pt = table.type(p0.type);
        if (pt.element != 0x1du || pt.arguments.size() != 1u) {
            return false;
        }
        if (source.token == 0x06003a17u) {
            return pt.arguments.front() == ot.arguments.front();
        }
        if (source.token == 0x06003a18u) {
            const auto& et = table.type(pt.arguments.front());
            return et.element == 0u && et.arguments.empty() &&
                   et.definition == Definition{*core, 0x02000320u};
        }
        return false;
    }
    case PlatformSyncService::ThrowMathMinMaxUInt32:
        return sink_info.arguments.size() == 1u &&
               table.type(sink_info.arguments[0]).element == 0x09u &&
               b.parameters.size() == 2u &&
               is_u32(b.parameters[0]) && is_u32(b.parameters[1]) && is_void_v(b.value);
    case PlatformSyncService::ThrowDestinationTooShort:
    case PlatformSyncService::ThrowNeedSingleChar:
    case PlatformSyncService::ThrowOverflow:
    case PlatformSyncService::ThrowIndexOutOfRange:
        return sink_info.arguments.empty() && b.parameters.empty() && is_void_v(b.value);
    case PlatformSyncService::ThrowInvalidOperation:
        if (source.token == 0x06000ccbu || source.token == 0x06000cd0u) {
            return sink_info.arguments.empty() && b.parameters.size() == 1u &&
                   is_i32(b.parameters[0]) && is_void_v(b.value);
        }
        return sink_info.arguments.empty() && b.parameters.empty() && is_void_v(b.value);
    case PlatformSyncService::FailCustomFormatter:
        return sink_info.arguments.size() == 1u &&
               sink_info.arguments == caller_info.arguments &&
               b.parameters.empty() && is_void_v(b.value);
    case PlatformSyncService::ThrowArgumentOutOfRangeArg:
        if (source.token == 0x0600244au) {
            return sink_info.arguments.empty() && b.parameters.empty() && is_void_v(b.value);
        }
        return sink_info.arguments.empty() && b.parameters.size() == 1u &&
               is_core_enum_i32(b.parameters[0], 0x020001e4u) && is_void_v(b.value);
    case PlatformSyncService::ThrowArgumentResource:
        if (source.token == 0x06003e36u) {
            return sink_info.arguments.empty() && b.parameters.empty() && is_void_v(b.value);
        }
        return sink_info.arguments.empty() && b.parameters.size() == 1u &&
               is_core_enum_i32(b.parameters[0], 0x020001e5u) && is_void_v(b.value);
    default:
        return false;
    }
}

void validate_platform_sync_wrapper(const InstantiationTable& table, MethodId caller,
                                    const ir::CheckedMethod& checked) {
    bool has_wrapper_service = false;
    for (const auto& site : checked.sites) {
        if (!is_platform_sync_service_tag(site.binding.service)) {
            continue;
        }
        const auto svc = platform_sync_service_from_tag(site.binding.service);
        if (svc != PlatformSyncService::CurrentManagedThreadId &&
            svc != PlatformSyncService::ProcessorCount) {
            has_wrapper_service = true;
            break;
        }
    }
    if (!has_wrapper_service) {
        return;
    }
    const auto reject = [] {
        throw Failure{Error::Unsupported, "Invalid projected platform/sync wrapper body"};
    };
    const auto& method = table.method(caller);
    const auto def = method.definition;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || def.image != *core || !authenticated_corelib(scope, *core)) {
        reject();
    }
    const auto& image = scope.image(*core);
    if (!matches_wrapper_token(image, def.token)) {
        reject();
    }

    // Reconstruct the exact proven wrapper IL bytes (pure-const) and decode.
    std::vector<std::uint8_t> expected;
    const auto copy_body = [&] {
        const auto body = image.body(def.token);
        expected.assign(body.il.data, body.il.data + body.il.size);
    };
    switch (def.token) {
    case 0x060000deu:
    case 0x0600058au:
    case 0x0600058bu:
        expected.push_back(0x02u);
        append_call_ret(expected, def.token);
        break;
    case 0x0600417du:
        expected.push_back(0x16u);
        expected.push_back(0x80u);
        append_u32_le(expected, 0x04000d94u);
        append_call_ret(expected, def.token);
        break;
    case 0x06004033u:
    case 0x060082c7u:
        append_call_ret(expected, def.token);
        break;
    case 0x06000ef8u:
    case 0x06000ef9u:
    case 0x06000efau:
    case 0x06000efbu:
    case 0x06000efcu:
    case 0x06000efdu:
    case 0x06000efeu:
    case 0x06000effu:
    case 0x06000f00u:
    case 0x06002449u:
    case 0x0600244au:
        expected.push_back(0x28u);
        append_u32_le(expected, def.token);
        expected.push_back(0x14u);
        expected.push_back(0x7au);
        break;
    case 0x0600402eu: {
        const auto body = image.body(def.token);
        expected.reserve(0x6fu);
        expected.insert(expected.end(), body.il.data, body.il.data + 0x59u);
        expected[0x19u] = 0x43u;
        expected[0x1au] = 0x00u;
        expected[0x1bu] = 0x00u;
        expected[0x1cu] = 0x00u;
        expected[0x34u] = 0x0au;
        expected[0x35u] = 0x00u;
        expected[0x36u] = 0x06u;
        expected[0x37u] = 0x00u;
        expected[0x3bu] = 0x06u;
        expected[0x3cu] = 0x00u;
        expected[0x49u] = 0x00u;
        expected[0x4au] = 0x00u;
        expected[0x4bu] = 0x00u;
        expected[0x4cu] = 0x00u;
        expected[0x4du] = 0x14u;
        expected.push_back(0x28u);
        append_u32_le(expected, def.token);
        expected.push_back(0x14u);
        expected.push_back(0x7au);
        expected.insert(expected.end(), body.il.data + 0x135u, body.il.data + 0x144u);
        break;
    }
    case 0x060005c8u:
        copy_body();
        for (std::uint32_t i = 0x12u; i <= 0x26u; ++i) expected[i] = 0x00u;
        expected[0x27u] = 0x14u;
        break;
    case 0x06003a17u:
        copy_body();
        for (std::uint32_t i = 0x47u; i <= 0x4fu; ++i) expected[i] = 0x00u;
        expected[0x50u] = 0x14u;
        break;
    case 0x06000f20u:
        copy_body();
        for (std::uint32_t i = 0x19u; i <= 0x1cu; ++i) expected[i] = 0x00u;
        expected[0x1du] = 0x14u;
        break;
    case 0x06008259u:
        copy_body();
        for (std::uint32_t i = 0x0du; i <= 0x10u; ++i) expected[i] = 0x00u;
        expected[0x11u] = 0x14u;
        break;
    case 0x060003c8u:
        copy_body();
        for (std::uint32_t i = 0x3cu; i <= 0x3fu; ++i) expected[i] = 0x00u;
        expected[0x40u] = 0x14u;
        break;
    case 0x060005e8u:
        copy_body();
        for (std::uint32_t i = 0x0cu; i <= 0x10u; ++i) expected[i] = 0x00u;
        break;
    case 0x060005eau:
        copy_body();
        for (std::uint32_t i = 0x0cu; i <= 0x10u; ++i) expected[i] = 0x00u;
        expected[0x18u] = 0x02u;
        for (std::uint32_t i = 0x19u; i <= 0x1eu; ++i) expected[i] = 0x00u;
        break;
    default:
        copy_body();
        break;
    }

    const auto decoded = il::decode({expected.data(), static_cast<std::uint32_t>(expected.size())});
    const auto find_il = [&](std::uint32_t off) -> const il::Decoded* {
        const auto it = std::lower_bound(
            decoded.begin(), decoded.end(), off,
            [](const il::Decoded& ins, std::uint32_t offset) { return ins.il_offset < offset; });
        return (it != decoded.end() && it->il_offset == off) ? &*it : nullptr;
    };

    // Track which site indices are live in checked.instructions.
    std::vector<bool> site_live(checked.sites.size(), false);
    for (const auto& ins : checked.instructions) {
        if (ins.op == ir::Op::Managed) {
            if (ins.y >= checked.sites.size()) {
                reject();
            }
            site_live[ins.y] = true;
        }
    }

    const auto field_matches = [&](std::uint32_t field_id, std::uint32_t operand) -> bool {
        if (!field_id) {
            return false;
        }
        const auto& fi = table.field(field_id);
        if (fi.definition.image != *core) {
            return false;
        }
        const auto tag = operand >> 24;
        if (tag == 0x04u) {
            return fi.definition.token == operand;
        }
        if (tag == 0x0au) {
            const auto owner_def = table.type(fi.owner).definition;
            return owner_def.image == *core &&
                   scope.find_declaration(*core, operand, owner_def, true) == fi.definition.token;
        }
        return false;
    };

    // 1. Every security-relevant ManagedSite must match the exact decoded IL
    //    opcode and metadata token at site.il_offset (blocks injected NewArray,
    //    replaced LoadString, stripped/retargeted StoreStatic, etc.).
    for (std::size_t idx = 0; idx < checked.sites.size(); ++idx) {
        const auto& site = checked.sites[idx];
        const auto* ins = find_il(site.il_offset);
        if (!ins) {
            reject();
        }
        if (is_platform_sync_service_tag(site.binding.service) && !site_live[idx]) {
            reject();
        }
        using il::Code;
        switch (site.op) {
        case ManagedOp::Call:
            if (ins->code != Code::Call && ins->code != Code::Callvirt) reject();
            break;
        case ManagedOp::CallVirt:
            if (ins->code != Code::Callvirt) reject();
            break;
        case ManagedOp::NewObject:
        case ManagedOp::NewDelegate:
            if (ins->code != Code::Newobj) reject();
            break;
        case ManagedOp::NewArray:
            if (ins->code != Code::Newarr) reject();
            break;
        case ManagedOp::LoadString:
            if (ins->code != Code::Ldstr || site.binding.symbol != ins->operand) reject();
            break;
        case ManagedOp::LoadStatic:
            if (ins->code != Code::Ldsfld || !field_matches(site.binding.symbol, ins->operand)) {
                reject();
            }
            break;
        case ManagedOp::StoreStatic:
            if (ins->code != Code::Stsfld || !field_matches(site.binding.symbol, ins->operand)) {
                reject();
            }
            break;
        case ManagedOp::StaticAddress:
            if (ins->code != Code::Ldsflda || !field_matches(site.binding.symbol, ins->operand)) {
                reject();
            }
            break;
        case ManagedOp::LoadField:
            if (ins->code != Code::Ldfld) reject();
            break;
        case ManagedOp::StoreField:
            if (ins->code != Code::Stfld) reject();
            break;
        case ManagedOp::FieldAddress:
            if (ins->code != Code::Ldflda) reject();
            break;
        case ManagedOp::Box:
            if (ins->code != Code::Box) reject();
            break;
        case ManagedOp::Unbox:
            if (ins->code != Code::Unbox) reject();
            break;
        case ManagedOp::UnboxAny:
            if (ins->code != Code::UnboxAny) reject();
            break;
        case ManagedOp::CastClass:
            if (ins->code != Code::Castclass) reject();
            break;
        case ManagedOp::IsInstance:
            if (ins->code != Code::Isinst) reject();
            break;
        case ManagedOp::Throw:
            if (ins->code != Code::Throw) reject();
            break;
        case ManagedOp::Rethrow:
            if (ins->code != Code::Rethrow) reject();
            break;
        case ManagedOp::InitObject:
            if (ins->code != Code::Initobj) reject();
            break;
        case ManagedOp::Return:
            if (ins->code != Code::Ret) reject();
            break;
        default:
            break;
        }
    }

    // 2. Branchless whole-body / critical wrappers must retain their exact
    //    required instructions & side effects (closes 0x0600417d stripped
    //    StoreStatic and 0x06000559 stripped LoadString tamper).
    if (def.token == 0x0600417du) {
        if (checked.instructions.size() != 4u || checked.sites.size() != 3u) {
            reject();
        }
        const auto& i0 = checked.instructions[0];
        const auto& i1 = checked.instructions[1];
        const auto& i2 = checked.instructions[2];
        const auto& i3 = checked.instructions[3];
        if (i0.op != ir::Op::ConstI32 || i0.il_offset != 0x00u || i0.y != 0u ||
            i1.op != ir::Op::Managed || i1.il_offset != 0x01u || i1.y >= checked.sites.size() ||
            i2.op != ir::Op::Managed || i2.il_offset != 0x06u || i2.y >= checked.sites.size() ||
            i3.op != ir::Op::Managed || i3.il_offset != 0x0bu || i3.y >= checked.sites.size()) {
            reject();
        }
        const auto& st = checked.sites[i1.y];
        const auto& cl = checked.sites[i2.y];
        const auto& rt = checked.sites[i3.y];
        if (st.op != ManagedOp::StoreStatic || st.il_offset != 0x01u || st.source != i0.x ||
            table.field(st.binding.symbol).definition != Definition{*core, 0x04000d94u} ||
            cl.op != ManagedOp::Call || cl.il_offset != 0x06u ||
            cl.binding.service != platform_sync_service_tag(PlatformSyncService::ProcessorSpeedCheck) ||
            rt.op != ManagedOp::Return || rt.il_offset != 0x0bu || rt.source != cl.destination) {
            reject();
        }
    } else if (def.token == 0x06000559u) {
        bool has_ldstr = false;
        bool has_guard = false;
        for (std::size_t idx = 0; idx < checked.sites.size(); ++idx) {
            if (!site_live[idx]) continue;
            const auto& site = checked.sites[idx];
            if (site.op == ManagedOp::LoadString && site.il_offset == 0x01u) {
                has_ldstr = true;
            } else if (site.op == ManagedOp::Call && site.il_offset == 0x06u &&
                       site.binding.service ==
                           platform_sync_service_tag(PlatformSyncService::ThrowIfNullPlatformArg)) {
                has_guard = true;
            }
        }
        if (!has_ldstr || !has_guard) {
            reject();
        }
    }
}

std::vector<TypeId> platform_sync_service_exception_types(InstantiationTable& table,
                                                          std::uint32_t service_tag) {
    const auto service = platform_sync_service_from_tag(service_tag);
    if (service == PlatformSyncService::None) {
        return {};
    }
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || !authenticated_corelib(scope, *core)) {
        return {};
    }
    const auto mod = table.module_type(*core);
    const auto nre = [&] { return table.core_type("NullReferenceException"); };
    const auto arg_ex = [&] { return table.bind_type_in(mod, 0x020000f5u); };
    const auto arg_null = [&] { return table.bind_type_in(mod, 0x020000f6u); };
    const auto arg_oor = [&] { return table.bind_type_in(mod, 0x020000f7u); };
    const auto lock_rec = [&] { return table.bind_type_in(mod, 0x020003cdu); };
    const auto sync_lock = [&] { return table.bind_type_in(mod, 0x020003ebu); };
    const auto fmt_ex = [&] { return table.bind_type_in(mod, 0x0200012eu); };
    const auto inv_op = [&] { return table.bind_type_in(mod, 0x02000173u); };
    const auto ovf_ex = [&] { return table.bind_type_in(mod, 0x020001aeu); };
    const auto ioor_ex = [&] { return table.bind_type_in(mod, 0x02000167u); };

    switch (service) {
    case PlatformSyncService::ProcessorNumberEx:
        return {nre()};
    case PlatformSyncService::GcGetMemoryInfo:
        return {nre(), arg_oor()};
    case PlatformSyncService::ThrowLockRecursion:
        return {lock_rec()};
    case PlatformSyncService::ThrowLockExitUnowned:
        return {sync_lock()};
    case PlatformSyncService::ThrowIfNullPlatformArg:
    case PlatformSyncService::ThrowArrayPoolNull:
    case PlatformSyncService::ClearArrayPoolBuffer:
        return {arg_null()};
    case PlatformSyncService::ThrowArrayPoolNotFromPool:
    case PlatformSyncService::ThrowMathMinMaxUInt32:
    case PlatformSyncService::ThrowDestinationTooShort:
    case PlatformSyncService::ThrowArgumentResource:
        return {arg_ex()};
    case PlatformSyncService::ThrowNeedSingleChar:
        return {fmt_ex()};
    case PlatformSyncService::ThrowInvalidOperation:
        return {inv_op()};
    case PlatformSyncService::ThrowOverflow:
        return {ovf_ex()};
    case PlatformSyncService::ThrowIndexOutOfRange:
        return {ioor_ex()};
    case PlatformSyncService::ThrowIfNegativeInt32:
    case PlatformSyncService::ThrowIfLessThanInt32:
    case PlatformSyncService::ThrowIfLessThanInt64:
    case PlatformSyncService::ThrowIfGreaterThanInt64:
    case PlatformSyncService::ThrowGcKindOutOfRange:
    case PlatformSyncService::ThrowArgumentOutOfRangeArg:
        return {arg_oor()};
    default:
        return {};
    }
}

PlatformSyncLayouts verify_platform_sync_layouts(InstantiationTable& table, LayoutTable& layouts) {
    if (!layouts.belongs_to(table)) {
        throw Failure{Error::BadArgument, "LayoutTable belongs to another InstantiationTable"};
    }
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    if (!core || !authenticated_corelib(scope, *core)) {
        throw Failure{Error::Unsupported,
                      "Platform/sync layouts require authenticated CoreLib 10.0.14"};
    }
    const auto mod = table.module_type(*core);
    PlatformSyncLayouts out{};

    out.processor_number = table.bind_type_in(mod, 0x0200002eu);
    out.gc_memory_info_data = table.bind_type_in(mod, 0x02000143u);
    out.string_type = table.primitive(0x0eu);
    out.int32_type = table.primitive(0x08u);
    out.int64_type = table.primitive(0x0au);

    out.null_reference_ex = table.core_type("NullReferenceException");
    out.argument_ex = table.bind_type_in(mod, 0x020000f5u);
    out.argument_null_ex = table.bind_type_in(mod, 0x020000f6u);
    out.argument_out_of_range_ex = table.bind_type_in(mod, 0x020000f7u);
    out.lock_recursion_ex = table.bind_type_in(mod, 0x020003cdu);
    out.synchronization_lock_ex = table.bind_type_in(mod, 0x020003ebu);
    out.format_ex = table.bind_type_in(mod, 0x0200012eu);
    out.invalid_operation_ex = table.bind_type_in(mod, 0x02000173u);
    out.overflow_ex = table.bind_type_in(mod, 0x020001aeu);
    out.index_out_of_range_ex = table.bind_type_in(mod, 0x02000167u);

    // Validate all non-finalizable closed layouts up front.
    const auto proc_storage = layouts.storage(out.processor_number);
    out.proc_num_size = proc_storage.size_bytes();
    out.proc_group_off =
        layouts.field_offset(find_field_by_token(table, out.processor_number, 0x040000b5u));
    out.proc_number_off =
        layouts.field_offset(find_field_by_token(table, out.processor_number, 0x040000b6u));
    out.proc_reserved_off =
        layouts.field_offset(find_field_by_token(table, out.processor_number, 0x040000b7u));
    if (out.proc_num_size != 4u || out.proc_group_off + 2u > out.proc_num_size ||
        out.proc_number_off + 1u > out.proc_num_size ||
        out.proc_reserved_off + 1u > out.proc_num_size) {
        throw Failure{Error::BadImage, "Unexpected PROCESSOR_NUMBER layout"};
    }

    (void)layouts.object_data(out.gc_memory_info_data);
    (void)layouts.object_data(out.null_reference_ex);
    (void)layouts.object_data(out.argument_ex);
    (void)layouts.object_data(out.argument_null_ex);
    (void)layouts.object_data(out.argument_out_of_range_ex);
    (void)layouts.object_data(out.lock_recursion_ex);
    (void)layouts.object_data(out.synchronization_lock_ex);
    (void)layouts.object_data(out.format_ex);
    (void)layouts.object_data(out.invalid_operation_ex);
    (void)layouts.object_data(out.overflow_ex);
    (void)layouts.object_data(out.index_out_of_range_ex);

    out.ref_bytes = layouts.storage(table.primitive(0x1cu)).size_bytes();

    const auto gc_off = [&](std::uint32_t ftok) {
        return layouts.field_offset(find_field_by_token(table, out.gc_memory_info_data, ftok));
    };
    out.gc_high_threshold = gc_off(0x0400043au);
    out.gc_total_available = gc_off(0x0400043bu);
    out.gc_memory_load = gc_off(0x0400043cu);
    out.gc_heap_size = gc_off(0x0400043du);
    out.gc_fragmented = gc_off(0x0400043eu);
    out.gc_total_committed = gc_off(0x0400043fu);
    out.gc_promoted = gc_off(0x04000440u);
    out.gc_pinned_count = gc_off(0x04000441u);
    out.gc_finalization_pending = gc_off(0x04000442u);
    out.gc_index = gc_off(0x04000443u);
    out.gc_generation = gc_off(0x04000444u);
    out.gc_pause_pct = gc_off(0x04000445u);
    out.gc_compacted = gc_off(0x04000446u);
    out.gc_concurrent = gc_off(0x04000447u);
    for (std::uint32_t i = 0; i < 5u; ++i) {
        const auto fid = find_field_by_token(table, out.gc_memory_info_data, 0x04000448u + i);
        out.gc_gen_info[i] = layouts.field_offset(fid);
        if (i == 0u) {
            out.gc_gen_info_size = layouts.storage(table.field(fid).value).size_bytes();
        }
    }
    for (std::uint32_t i = 0; i < 2u; ++i) {
        const auto fid = find_field_by_token(table, out.gc_memory_info_data, 0x0400044du + i);
        out.gc_pause_duration[i] = layouts.field_offset(fid);
        if (i == 0u) {
            out.gc_pause_duration_size = layouts.storage(table.field(fid).value).size_bytes();
        }
    }
    if ((out.gc_gen_info_size % 8u) != 0u || (out.gc_pause_duration_size % 8u) != 0u) {
        throw Failure{Error::BadImage, "Unexpected GCMemoryInfoData nested struct layout"};
    }

    const auto ex_type = table.bind_type_in(mod, 0x02000093u);
    out.ex_hresult = layouts.field_offset(find_field_by_name(table, ex_type, "_HResult"));
    out.ex_xcode = layouts.field_offset(find_field_by_name(table, ex_type, "_xcode"));
    out.ex_message = layouts.field_offset(find_field_by_name(table, ex_type, "_message"));
    out.arg_ex_param_name =
        layouts.field_offset(find_field_by_name(table, out.argument_ex, "_paramName"));
    out.arg_oor_actual_value =
        layouts.field_offset(find_field_by_name(table, out.argument_out_of_range_ex, "_actualValue"));
    if (layouts.storage(out.int32_type).size_bytes() != 4u ||
        layouts.storage(out.int64_type).size_bytes() != 8u) {
        throw Failure{Error::BadImage, "Unexpected primitive integer layout"};
    }

    return out;
}

void execute_platform_sync_service(PlatformSyncCallContext& call) {
    const auto service = platform_sync_service_from_tag(call.site.binding.service);
    if (service == PlatformSyncService::None) {
        throw Failure{Error::Unsupported, "Invalid platform/sync service tag"};
    }
    auto& heap = call.heap;
    auto& table = heap.instances();
    auto& values = call.values;
    const auto first = call.site.source;
    const auto dst = call.site.destination;

    switch (service) {
    case PlatformSyncService::ProcessorNumberEx: {
        const auto pl = verify_platform_sync_layouts(table, call.layouts);
        const auto target = values.address(first);
        if (target.is_null()) {
            raise_managed_exception(call, pl, pl.null_reference_ex, 0x80004003u);
            return;
        }
        if (target.only_zero() || target.staged_zero_window() ||
            !target.writable_storage() || target.size_bytes() < pl.proc_num_size ||
            target.contains_reference() || target.contains_function()) {
            throw Failure{Error::Unsupported, "Invalid PROCESSOR_NUMBER out address"};
        }
        const auto full = target.slice(0u, pl.proc_num_size);
        full.check_block_permission(true);
        full.slice(pl.proc_group_off, 2u).store_bits(0u);
        full.slice(pl.proc_number_off, 1u).store_bits(0u);
        full.slice(pl.proc_reserved_off, 1u).store_bits(0u);
        if (target.owner().address) {
            call.wrote_heap = true;
        }
        values.set_bits(dst, 0u);
        return;
    }

    case PlatformSyncService::ProcessorSpeedCheck:
        values.set_bits(dst, 1u);  // true (fast path; s_processorIdRefreshRate = 0 written in IL)
        return;

    case PlatformSyncService::ProcessorCount:
        values.set_bits(dst, 1u);  // Single-owner deterministic logical processor count
        return;

    case PlatformSyncService::CurrentManagedThreadId: {
        const std::uint32_t tid = call.logical_thread_id == 2u ? 2u : 1u;
        values.set_bits(dst, tid);
        return;
    }

    case PlatformSyncService::GcGetMemoryInfo: {
        const auto pl = verify_platform_sync_layouts(table, call.layouts);
        const auto data_obj = values.reference(first);
        const auto kind = static_cast<std::int32_t>(values.load_bits(first + 1u));
        if (!data_obj.address) {
            raise_managed_exception(call, pl, pl.null_reference_ex, 0x80004003u);
            return;
        }
        if (heap.type_id(data_obj) != pl.gc_memory_info_data) {
            throw Failure{Error::BadArgument, "Expected GCMemoryInfoData instance"};
        }
        if (kind < 0 || kind > 3) {
            raise_managed_exception(call, pl, pl.argument_out_of_range_ex, 0x80131502u,
                                    "Argument must be between Any and Background.",
                                    {}, true, "kind");
            return;
        }
        auto& gc_heap = heap.heap();
        const std::uint64_t max_i64 = static_cast<std::uint64_t>(INT64_MAX);
        const std::uint64_t budget = std::min<std::uint64_t>(gc_heap.budget_bytes(), max_i64);
        const std::uint64_t live = std::min<std::uint64_t>(gc_heap.live_bytes(), max_i64);
        const std::uint64_t high_threshold = std::max<std::uint64_t>(1u, (budget / 10u) * 9u);
        const std::uint64_t committed = live;
        const std::uint64_t pending_fin =
            std::min<std::uint64_t>(gc_heap.pending_finalizers(), max_i64);
        const std::uint64_t epoch = std::min<std::uint64_t>(gc_heap.collection_epoch(), max_i64);

        const auto payload = vm::ManagedAccess::payload(gc_heap, data_obj);
        payload.slice(pl.gc_high_threshold, 8u).store_bits(high_threshold);
        payload.slice(pl.gc_total_available, 8u).store_bits(budget);
        payload.slice(pl.gc_memory_load, 8u).store_bits(live);
        payload.slice(pl.gc_heap_size, 8u).store_bits(live);
        payload.slice(pl.gc_fragmented, 8u).store_bits(0u);
        payload.slice(pl.gc_total_committed, 8u).store_bits(committed);
        payload.slice(pl.gc_promoted, 8u).store_bits(0u);
        payload.slice(pl.gc_pinned_count, 8u).store_bits(0u);
        payload.slice(pl.gc_finalization_pending, 8u).store_bits(pending_fin);
        payload.slice(pl.gc_index, 8u).store_bits(epoch);
        payload.slice(pl.gc_generation, 4u).store_bits(0u);
        payload.slice(pl.gc_pause_pct, 4u).store_bits(0u);
        payload.slice(pl.gc_compacted, 1u).store_bits(0u);
        payload.slice(pl.gc_concurrent, 1u).store_bits(0u);
        for (std::uint32_t i = 0; i < 5u; ++i) {
            for (std::uint32_t off = 0; off < pl.gc_gen_info_size; off += 8u) {
                payload.slice(pl.gc_gen_info[i] + off, 8u).store_bits(0u);
            }
        }
        for (std::uint32_t i = 0; i < 2u; ++i) {
            for (std::uint32_t off = 0; off < pl.gc_pause_duration_size; off += 8u) {
                payload.slice(pl.gc_pause_duration[i] + off, 8u).store_bits(0u);
            }
        }
        call.wrote_heap = true;
        return;
    }

    case PlatformSyncService::FailContendedLockWait:
        throw Failure{Error::Unsupported, "Contended Lock requires a blocking path"};

    case PlatformSyncService::FailCustomFormatter:
        throw Failure{Error::Unsupported,
                      "Custom ICustomFormatter in DefaultInterpolatedStringHandler is not supported"};

    case PlatformSyncService::EmptyEnvironmentVariable:
        values.set_reference(dst, {});
        return;

    case PlatformSyncService::ThrowLockRecursion: {
        const auto pl = verify_platform_sync_layouts(table, call.layouts);
        raise_managed_exception(
            call, pl, pl.lock_recursion_ex, 0x80131500u,
            "The lock has reached the limit of recursive enters.");
        return;
    }

    case PlatformSyncService::ThrowLockExitUnowned: {
        const auto pl = verify_platform_sync_layouts(table, call.layouts);
        raise_managed_exception(
            call, pl, pl.synchronization_lock_ex, 0x80131518u,
            "The calling thread does not hold the lock.");
        return;
    }

    case PlatformSyncService::ThrowIfNullPlatformArg: {
        const auto arg = values.reference(first);
        if (!arg.address) {
            const auto pl = verify_platform_sync_layouts(table, call.layouts);
            const auto param_name = values.reference(first + 1u);
            raise_managed_exception(call, pl, pl.argument_null_ex, 0x80004003u,
                                    "Value cannot be null.", param_name, true);
        }
        return;
    }

    case PlatformSyncService::ThrowArrayPoolNull: {
        const auto pl = verify_platform_sync_layouts(table, call.layouts);
        const auto arg_enum = static_cast<std::uint32_t>(values.load_bits(first));
        std::string_view pname;
        if (arg_enum == 0x02u) {
            pname = "array";
        } else if (arg_enum == 0x04u) {
            pname = "key";
        } else {
            throw Failure{Error::BadArgument, "Unexpected ExceptionArgument for ThrowArrayPoolNull"};
        }
        raise_managed_exception(call, pl, pl.argument_null_ex, 0x80004003u,
                                "Value cannot be null.", {}, true, pname);
        return;
    }

    case PlatformSyncService::ThrowArrayPoolNotFromPool: {
        const auto pl = verify_platform_sync_layouts(table, call.layouts);
        raise_managed_exception(
            call, pl, pl.argument_ex, 0x80070057u,
            "The buffer is not associated with this pool and may not be returned to it.",
            {}, true, "array");
        return;
    }

    case PlatformSyncService::ThrowIfNegativeInt32: {
        const auto value = static_cast<std::int32_t>(values.load_bits(first));
        if (value < 0) {
            const auto pl = verify_platform_sync_layouts(table, call.layouts);
            const auto param_name = values.reference(first + 1u);
            std::string suffix = " ('";
            append_i64_ascii(suffix, value);
            suffix += "') must be a non-negative value.";
            const auto utf16 = format_param_oor_utf16(heap, pl.string_type, param_name, suffix);
            raise_managed_exception_utf16(
                call, pl, pl.argument_out_of_range_ex, 0x80131502u,
                {utf16.data(), static_cast<std::uint32_t>(utf16.size())},
                param_name, true, {},
                {BoxedActual::Kind::I32, static_cast<std::uint32_t>(value)});
        }
        return;
    }

    case PlatformSyncService::ThrowIfLessThanInt32: {
        const auto value = static_cast<std::int32_t>(values.load_bits(first));
        const auto other = static_cast<std::int32_t>(values.load_bits(first + 1u));
        if (value < other) {
            const auto pl = verify_platform_sync_layouts(table, call.layouts);
            const auto param_name = values.reference(first + 2u);
            std::string suffix = " ('";
            append_i64_ascii(suffix, value);
            suffix += "') must be greater than or equal to '";
            append_i64_ascii(suffix, other);
            suffix += "'.";
            const auto utf16 = format_param_oor_utf16(heap, pl.string_type, param_name, suffix);
            raise_managed_exception_utf16(
                call, pl, pl.argument_out_of_range_ex, 0x80131502u,
                {utf16.data(), static_cast<std::uint32_t>(utf16.size())},
                param_name, true, {},
                {BoxedActual::Kind::I32, static_cast<std::uint32_t>(value)});
        }
        return;
    }

    case PlatformSyncService::ThrowIfLessThanInt64: {
        const auto value = static_cast<std::int64_t>(values.load_bits(first));
        const auto other = static_cast<std::int64_t>(values.load_bits(first + 1u));
        if (value < other) {
            const auto pl = verify_platform_sync_layouts(table, call.layouts);
            const auto param_name = values.reference(first + 2u);
            std::string suffix = " ('";
            append_i64_ascii(suffix, value);
            suffix += "') must be greater than or equal to '";
            append_i64_ascii(suffix, other);
            suffix += "'.";
            const auto utf16 = format_param_oor_utf16(heap, pl.string_type, param_name, suffix);
            raise_managed_exception_utf16(
                call, pl, pl.argument_out_of_range_ex, 0x80131502u,
                {utf16.data(), static_cast<std::uint32_t>(utf16.size())},
                param_name, true, {},
                {BoxedActual::Kind::I64, static_cast<std::uint64_t>(value)});
        }
        return;
    }

    case PlatformSyncService::ThrowIfGreaterThanInt64: {
        const auto value = static_cast<std::int64_t>(values.load_bits(first));
        const auto other = static_cast<std::int64_t>(values.load_bits(first + 1u));
        if (value > other) {
            const auto pl = verify_platform_sync_layouts(table, call.layouts);
            const auto param_name = values.reference(first + 2u);
            std::string suffix = " ('";
            append_i64_ascii(suffix, value);
            suffix += "') must be less than or equal to '";
            append_i64_ascii(suffix, other);
            suffix += "'.";
            const auto utf16 = format_param_oor_utf16(heap, pl.string_type, param_name, suffix);
            raise_managed_exception_utf16(
                call, pl, pl.argument_out_of_range_ex, 0x80131502u,
                {utf16.data(), static_cast<std::uint32_t>(utf16.size())},
                param_name, true, {},
                {BoxedActual::Kind::I64, static_cast<std::uint64_t>(value)});
        }
        return;
    }

    case PlatformSyncService::ThrowGcKindOutOfRange: {
        const auto pl = verify_platform_sync_layouts(table, call.layouts);
        const auto param_name = values.reference(first);
        raise_managed_exception(call, pl, pl.argument_out_of_range_ex, 0x80131502u,
                                "Argument must be between Any and Background.",
                                param_name, true);
        return;
    }

    case PlatformSyncService::ClearArrayPoolBuffer: {
        const auto arr = values.reference(first);
        if (!arr.address) {
            const auto pl = verify_platform_sync_layouts(table, call.layouts);
            raise_managed_exception(call, pl, pl.argument_null_ex, 0x80004003u,
                                    "Value cannot be null.", {}, true, "array");
            return;
        }
        auto& gc_heap = heap.heap();
        const auto& arr_type = gc_heap.type(arr);
        if (arr_type.shape != gc::HeapShape::Array) {
            throw Failure{Error::BadArgument, "Expected SZArray for ClearArrayPoolBuffer"};
        }
        const std::uint32_t len = gc_heap.length(arr);
        if (len == 0u) {
            return;
        }
        const std::uint32_t elem_size = std::max<std::uint32_t>(1u, arr_type.layout.size_bytes());
        const std::uint32_t step =
            std::max<std::uint32_t>(1u, vm::ManagedAccess::max_batch_bytes / elem_size);
        for (std::uint32_t pos = 0u; pos < len;) {
            if (call.charge_steps) {
                call.charge_steps(call.steps_ctx, 1u);
            }
            const std::uint32_t count = std::min<std::uint32_t>(step, len - pos);
            vm::ManagedAccess::elements(gc_heap, arr, pos, count).clear();
            pos += count;
        }
        call.wrote_heap = true;
        return;
    }

    case PlatformSyncService::ThrowMathMinMaxUInt32: {
        const auto pl = verify_platform_sync_layouts(table, call.layouts);
        const auto min_val = static_cast<std::uint32_t>(values.load_bits(first));
        const auto max_val = static_cast<std::uint32_t>(values.load_bits(first + 1u));
        std::string msg = "'";
        append_u64_ascii(msg, min_val);
        msg += "' cannot be greater than ";
        append_u64_ascii(msg, max_val);
        msg += ".";
        raise_managed_exception(call, pl, pl.argument_ex, 0x80070057u, msg, {}, false);
        return;
    }

    case PlatformSyncService::ThrowDestinationTooShort: {
        const auto pl = verify_platform_sync_layouts(table, call.layouts);
        raise_managed_exception(call, pl, pl.argument_ex, 0x80070057u,
                                "Destination is too short.", {}, true, "destination");
        return;
    }

    case PlatformSyncService::ThrowNeedSingleChar: {
        const auto pl = verify_platform_sync_layouts(table, call.layouts);
        raise_managed_exception(call, pl, pl.format_ex, 0x80131537u,
                                "String must be exactly one character long.", {}, false);
        return;
    }

    case PlatformSyncService::ThrowArgumentOutOfRangeArg: {
        const auto pl = verify_platform_sync_layouts(table, call.layouts);
        if (call.site.count == 0u) {
            raise_managed_exception(call, pl, pl.argument_out_of_range_ex, 0x80131502u,
                                    "Specified argument was out of the range of valid values.",
                                    {}, true);
        } else {
            const auto arg_enum = static_cast<std::uint32_t>(values.load_bits(first));
            std::string_view pname = (arg_enum == 0x21u) ? "start" : "value";
            raise_managed_exception(call, pl, pl.argument_out_of_range_ex, 0x80131502u,
                                    "Specified argument was out of the range of valid values.",
                                    {}, true, pname);
        }
        return;
    }

    case PlatformSyncService::ThrowArgumentResource: {
        const auto pl = verify_platform_sync_layouts(table, call.layouts);
        if (call.site.count == 0u) {
            raise_managed_exception(call, pl, pl.argument_ex, 0x80070057u,
                                    "Argument must be initialized to false", {}, true, "lockTaken");
        } else {
            raise_managed_exception(call, pl, pl.argument_ex, 0x80070057u,
                                    "An item with the same key has already been added.", {}, false);
        }
        return;
    }

    case PlatformSyncService::ThrowInvalidOperation: {
        const auto pl = verify_platform_sync_layouts(table, call.layouts);
        const auto sink_tok = table.method(call.site.binding.symbol).definition.token;
        std::string_view msg = "Operation is not valid due to the current state of the object.";
        if (sink_tok == 0x06002496u) {
            msg = "Enumeration has either not started or has already finished.";
        } else if (sink_tok == 0x06002494u) {
            const auto index = static_cast<std::int32_t>(values.load_bits(first));
            msg = (index <= 0) ? "Enumeration has not started. Call MoveNext."
                               : "Enumeration already finished.";
        } else if (sink_tok == 0x06002239u) {
            msg = "Operations that change non-concurrent collections must have exclusive access. "
                  "A concurrent update was performed on this collection and corrupted its state. "
                  "The collection's state is no longer correct.";
        }
        raise_managed_exception(call, pl, pl.invalid_operation_ex, 0x80131509u, msg, {}, false);
        return;
    }

    case PlatformSyncService::ThrowOverflow: {
        const auto pl = verify_platform_sync_layouts(table, call.layouts);
        const auto sink_tok = table.method(call.site.binding.symbol).definition.token;
        std::string_view msg = "Value was either too large or too small.";
        switch (sink_tok) {
        case 0x06000ef8u: msg = "Value was either too large or too small for a character."; break;
        case 0x06000ef9u: msg = "Value was either too large or too small for an unsigned byte."; break;
        case 0x06000efau: msg = "Value was either too large or too small for a signed byte."; break;
        case 0x06000efbu: msg = "Value was either too large or too small for an Int16."; break;
        case 0x06000efcu: msg = "Value was either too large or too small for a UInt16."; break;
        case 0x06000efdu:
        case 0x060022e7u: msg = "Value was either too large or too small for an Int32."; break;
        case 0x06000efeu: msg = "Value was either too large or too small for a UInt32."; break;
        case 0x06000effu: msg = "Value was either too large or too small for an Int64."; break;
        case 0x06000f00u: msg = "Value was either too large or too small for a UInt64."; break;
        default: break;
        }
        raise_managed_exception(call, pl, pl.overflow_ex, 0x80131516u, msg, {}, false);
        return;
    }

    case PlatformSyncService::ThrowIndexOutOfRange: {
        const auto pl = verify_platform_sync_layouts(table, call.layouts);
        raise_managed_exception(call, pl, pl.index_out_of_range_ex, 0x80131508u,
                                "Index was outside the bounds of the array.", {}, false);
        return;
    }

    default:
        throw Failure{Error::Unsupported, "Unsupported platform/sync service"};
    }
}

}  // namespace novaclr::bcl::net10
