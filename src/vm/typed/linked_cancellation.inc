#include "vm/typed/linked_cancellation.h"

#include "metadata/user_string.h"
#include "vm/typed/ambient.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/exception_extra.h"

#include <algorithm>
#include <cstring>
#include <set>

namespace novaclr::vm::typed {
namespace {

struct CancelMethodSpec {
    uint32_t token;
    const char* type;
    const char* name;
    uint16_t flags;
    uint16_t impl;
    const char* signature;
};

constexpr CancelMethodSpec cancel_bodies[] = {
    {0x060005AAu, "System.Exception", ".ctor", 0x1886u, 0x0000u, "200001"},
    {0x060005ABu, "System.Exception", ".ctor", 0x1886u, 0x0000u, "2001010e"},
    {0x060005ACu, "System.Exception", ".ctor", 0x1886u, 0x0000u, "2002010e12824c"},
    {0x060005BCu, "System.Exception", "set_HResult", 0x0886u, 0x0000u, "20010108"},
    {0x060005E8u, "System.GC", "SuppressFinalize", 0x0096u, 0x0000u, "0001011c"},
    {0x060006EDu, "System.Object", ".ctor", 0x1886u, 0x0000u, "200001"},
    {0x060006F3u, "System.Object", "GetHashCode", 0x01C6u, 0x0000u, "200008"},
    {0x06000BF3u, "System.AggregateException", ".ctor", 0x1886u, 0x0000u, "2001011512ab240112824c"},
    {0x06000BF5u, "System.AggregateException", ".ctor", 0x1886u, 0x0000u, "2002010e1512ab240112824c"},
    {0x06000BF7u, "System.AggregateException", ".ctor", 0x1881u, 0x0000u, "2003010e1d12824c02"},
    {0x06000C87u, "System.ArgumentException", ".ctor", 0x1886u, 0x0000u, "2001010e"},
    {0x06000C8Au, "System.ArgumentException", ".ctor", 0x1886u, 0x0000u, "2002010e0e"},
    {0x06000C95u, "System.ArgumentNullException", ".ctor", 0x1886u, 0x0000u, "2001010e"},
    {0x06000C99u, "System.ArgumentNullException", "ThrowIfNull", 0x0096u, 0x0000u, "0002011c0e"},
    {0x06000C9Du, "System.ArgumentNullException", "Throw", 0x0093u, 0x0000u, "0001010e"},
    {0x060016EFu, "System.Int64", "GetHashCode", 0x00C6u, 0x0000u, "200008"},
    {0x060018C5u, "System.InvalidOperationException", ".ctor", 0x1886u, 0x0000u, "2001010e"},
    {0x06001BF1u, "System.ObjectDisposedException", ".ctor", 0x1886u, 0x0000u, "2002010e0e"},
    {0x06001C21u, "System.OperationCanceledException", "get_CancellationToken", 0x0886u, 0x0000u, "2000118eb0"},
    {0x06001C22u, "System.OperationCanceledException", "set_CancellationToken", 0x0881u, 0x0000u, "200101118eb0"},
    {0x06001C23u, "System.OperationCanceledException", ".ctor", 0x1886u, 0x0000u, "200001"},
    {0x06001C24u, "System.OperationCanceledException", ".ctor", 0x1886u, 0x0000u, "2001010e"},
    {0x06001C25u, "System.OperationCanceledException", ".ctor", 0x1886u, 0x0000u, "2002010e12824c"},
    {0x06001C26u, "System.OperationCanceledException", ".ctor", 0x1886u, 0x0000u, "200101118eb0"},
    {0x06001C27u, "System.OperationCanceledException", ".ctor", 0x1886u, 0x0000u, "2002010e118eb0"},
    {0x06001C28u, "System.OperationCanceledException", ".ctor", 0x1886u, 0x0000u, "2003010e12824c118eb0"},
    {0x06001F66u, "System.SR", "get_AggregateException_ctor_DefaultMessage", 0x0893u, 0x0000u, "00000e"},
    {0x06001F67u, "System.SR", "get_AggregateException_ctor_InnerExceptionNull", 0x0893u, 0x0000u, "00000e"},
    {0x06001FC5u, "System.SR", "get_Arg_InvalidOperationException", 0x0893u, 0x0000u, "00000e"},
    {0x06002132u, "System.SR", "get_ArgumentNull_Generic", 0x0893u, 0x0000u, "00000e"},
    {0x0600219Bu, "System.SR", "get_CancellationTokenSource_Disposed", 0x0893u, 0x0000u, "00000e"},
    {0x060022D9u, "System.SR", "get_ObjectDisposed_Generic", 0x0893u, 0x0000u, "00000e"},
    {0x060022E0u, "System.SR", "get_OperationCanceled", 0x0893u, 0x0000u, "00000e"},
    {0x0600243Eu, "System.SystemException", ".ctor", 0x1886u, 0x0000u, "2001010e"},
    {0x0600243Fu, "System.SystemException", ".ctor", 0x1886u, 0x0000u, "2002010e12824c"},
    {0x06002488u, "System.ThrowHelper", "ThrowObjectDisposedException", 0x0093u, 0x0000u, "000101118794"},
    {0x060024BEu, "System.ThrowHelper", "GetResourceString", 0x0091u, 0x0000u, "00010e118794"},
    {0x06003E55u, "System.Threading.SynchronizationContext", "get_Current", 0x0896u, 0x0000u, "0000128e50"},
    {0x06003E58u, "System.Threading.SynchronizationContext", "Send", 0x01C6u, 0x0000u, "200201128f9c1c"},
    {0x06003F6Bu, "System.Threading.CancellationToken", "get_None", 0x0896u, 0x0000u, "0000118eb0"},
    {0x06003F6Cu, "System.Threading.CancellationToken", "get_IsCancellationRequested", 0x0886u, 0x0000u, "200002"},
    {0x06003F6Du, "System.Threading.CancellationToken", "get_CanBeCanceled", 0x0886u, 0x0000u, "200002"},
    {0x06003F6Fu, "System.Threading.CancellationToken", ".ctor", 0x1883u, 0x0000u, "200101128ebc"},
    {0x06003F70u, "System.Threading.CancellationToken", ".ctor", 0x1886u, 0x0000u, "20010102"},
    {0x06003F71u, "System.Threading.CancellationToken", "Register", 0x0086u, 0x0000u, "2001118eb8128360"},
    {0x06003F72u, "System.Threading.CancellationToken", "Register", 0x0086u, 0x0000u, "2002118eb812836002"},
    {0x06003F73u, "System.Threading.CancellationToken", "Register", 0x0086u, 0x0000u, "2002118eb815128364011c1c"},
    {0x06003F75u, "System.Threading.CancellationToken", "Register", 0x0086u, 0x0000u, "2003118eb815128364011c1c02"},
    {0x06003F76u, "System.Threading.CancellationToken", "UnsafeRegister", 0x0086u, 0x0000u, "2002118eb815128364011c1c"},
    {0x06003F78u, "System.Threading.CancellationToken", "Register", 0x0081u, 0x0000u, "2004118eb81282201c0202"},
    {0x06003F79u, "System.Threading.CancellationToken", "Equals", 0x01E6u, 0x0000u, "200102118eb0"},
    {0x06003F7Bu, "System.Threading.CancellationToken", "GetHashCode", 0x00C6u, 0x0000u, "200008"},
    {0x06003F7Cu, "System.Threading.CancellationToken", "op_Equality", 0x0896u, 0x0000u, "000202118eb0118eb0"},
    {0x06003F7Du, "System.Threading.CancellationToken", "op_Inequality", 0x0896u, 0x0000u, "000202118eb0118eb0"},
    {0x06003F7Eu, "System.Threading.CancellationToken", "ThrowIfCancellationRequested", 0x0086u, 0x0000u, "200001"},
    {0x06003F7Fu, "System.Threading.CancellationToken", "ThrowOperationCanceledException", 0x0081u, 0x0000u, "200001"},
    {0x06003F80u, "System.Threading.CancellationToken+<>c", ".cctor", 0x1891u, 0x0000u, "000001"},
    {0x06003F81u, "System.Threading.CancellationToken+<>c", ".ctor", 0x1886u, 0x0000u, "200001"},
    {0x06003F82u, "System.Threading.CancellationToken+<>c", "<Register>b__12_0", 0x0083u, 0x0000u, "2001011c"},
    {0x06003F83u, "System.Threading.CancellationTokenRegistration", ".ctor", 0x1883u, 0x0000u, "2002010a128edc"},
    {0x06003F84u, "System.Threading.CancellationTokenRegistration", "Dispose", 0x01E6u, 0x0000u, "200001"},
    {0x06003F85u, "System.Threading.CancellationTokenRegistration", "DisposeAsync", 0x01E6u, 0x0000u, "20001192ec"},
    {0x06003F86u, "System.Threading.CancellationTokenRegistration", "get_Token", 0x0886u, 0x0000u, "2000118eb0"},
    {0x06003F87u, "System.Threading.CancellationTokenRegistration", "Unregister", 0x0086u, 0x0000u, "200002"},
    {0x06003F88u, "System.Threading.CancellationTokenRegistration", "op_Equality", 0x0896u, 0x0000u, "000202118eb8118eb8"},
    {0x06003F89u, "System.Threading.CancellationTokenRegistration", "op_Inequality", 0x0896u, 0x0000u, "000202118eb8118eb8"},
    {0x06003F8Bu, "System.Threading.CancellationTokenRegistration", "Equals", 0x01E6u, 0x0000u, "200102118eb8"},
    {0x06003F8Cu, "System.Threading.CancellationTokenRegistration", "GetHashCode", 0x00C6u, 0x0000u, "200008"},
    {0x06003F8Du, "System.Threading.CancellationTokenRegistration", "<Dispose>g__WaitForCallbackIfNecessary|3_0", 0x0093u, 0x0000u, "0002010a128edc"},
    {0x06003F8Eu, "System.Threading.CancellationTokenRegistration", "<DisposeAsync>g__WaitForCallbackIfNecessaryAsync|4_0", 0x0093u, 0x0000u, "00021192ec0a128edc"},
    {0x06003F90u, "System.Threading.CancellationTokenSource", "get_IsCancellationRequested", 0x0886u, 0x0000u, "200002"},
    {0x06003F91u, "System.Threading.CancellationTokenSource", "get_IsCancellationCompleted", 0x0883u, 0x0000u, "200002"},
    {0x06003F92u, "System.Threading.CancellationTokenSource", "get_Token", 0x0886u, 0x0000u, "2000118eb0"},
    {0x06003F94u, "System.Threading.CancellationTokenSource", ".ctor", 0x1886u, 0x0000u, "200001"},
    {0x06003F99u, "System.Threading.CancellationTokenSource", "Cancel", 0x0086u, 0x0000u, "200001"},
    {0x06003F9Au, "System.Threading.CancellationTokenSource", "Cancel", 0x0086u, 0x0000u, "20010102"},
    {0x06003F9Fu, "System.Threading.CancellationTokenSource", "TryReset", 0x0086u, 0x0000u, "200002"},
    {0x06003FA0u, "System.Threading.CancellationTokenSource", "Dispose", 0x01E6u, 0x0000u, "200001"},
    {0x06003FA1u, "System.Threading.CancellationTokenSource", "Dispose", 0x01C4u, 0x0000u, "20010102"},
    {0x06003FA2u, "System.Threading.CancellationTokenSource", "ThrowIfDisposed", 0x0081u, 0x0000u, "200001"},
    {0x06003FA3u, "System.Threading.CancellationTokenSource", "Register", 0x0083u, 0x0000u, "2004118eb81282201c128e50128f04"},
    {0x06003FA4u, "System.Threading.CancellationTokenSource", "NotifyCancellation", 0x0081u, 0x0000u, "20010102"},
    {0x06003FA5u, "System.Threading.CancellationTokenSource", "TransitionToCancellationRequested", 0x0081u, 0x0000u, "200002"},
    {0x06003FA6u, "System.Threading.CancellationTokenSource", "ExecuteCallbackHandlers", 0x0081u, 0x0000u, "20010102"},
    {0x06003FA7u, "System.Threading.CancellationTokenSource", "CreateLinkedTokenSource", 0x0096u, 0x0000u, "0002128ebc118eb0118eb0"},
    {0x06003FA8u, "System.Threading.CancellationTokenSource", "CreateLinkedTokenSource", 0x0096u, 0x0000u, "0001128ebc118eb0"},
    {0x06003FABu, "System.Threading.CancellationTokenSource", "Invoke", 0x0091u, 0x0000u, "0003011282201c128ebc"},
    {0x06003FACu, "System.Threading.CancellationTokenSource", ".cctor", 0x1891u, 0x0000u, "000001"},
    {0x06003FADu, "System.Threading.CancellationTokenSource+Linked1CancellationTokenSource", ".ctor", 0x1883u, 0x0000u, "200101118eb0"},
    {0x06003FAEu, "System.Threading.CancellationTokenSource+Linked1CancellationTokenSource", "Dispose", 0x00C4u, 0x0000u, "20010102"},
    {0x06003FAFu, "System.Threading.CancellationTokenSource+Linked2CancellationTokenSource", ".ctor", 0x1883u, 0x0000u, "200201118eb0118eb0"},
    {0x06003FB0u, "System.Threading.CancellationTokenSource+Linked2CancellationTokenSource", "Dispose", 0x00C4u, 0x0000u, "20010102"},
    {0x06003FB3u, "System.Threading.CancellationTokenSource+LinkedNCancellationTokenSource", ".cctor", 0x1891u, 0x0000u, "000001"},
    {0x06003FB4u, "System.Threading.CancellationTokenSource+LinkedNCancellationTokenSource+<>c", ".cctor", 0x1891u, 0x0000u, "000001"},
    {0x06003FB5u, "System.Threading.CancellationTokenSource+LinkedNCancellationTokenSource+<>c", ".ctor", 0x1886u, 0x0000u, "200001"},
    {0x06003FB6u, "System.Threading.CancellationTokenSource+LinkedNCancellationTokenSource+<>c", "<.cctor>b__4_0", 0x0083u, 0x0000u, "2001011c"},
    {0x06003FB7u, "System.Threading.CancellationTokenSource+Registrations", ".ctor", 0x1886u, 0x0000u, "200101128ebc"},
    {0x06003FB8u, "System.Threading.CancellationTokenSource+Registrations", "Recycle", 0x0081u, 0x0100u, "200101128edc"},
    {0x06003FB9u, "System.Threading.CancellationTokenSource+Registrations", "Unregister", 0x0086u, 0x0000u, "2002020a128edc"},
    {0x06003FBAu, "System.Threading.CancellationTokenSource+Registrations", "UnregisterAll", 0x0086u, 0x0000u, "200001"},
    {0x06003FBDu, "System.Threading.CancellationTokenSource+Registrations", "EnterLock", 0x0086u, 0x0000u, "200001"},
    {0x06003FBEu, "System.Threading.CancellationTokenSource+Registrations", "ExitLock", 0x0086u, 0x0000u, "200001"},
    {0x06003FC2u, "System.Threading.CancellationTokenSource+CallbackNode", ".ctor", 0x1886u, 0x0000u, "200101128ed4"},
    {0x06003FC3u, "System.Threading.CancellationTokenSource+CallbackNode", "ExecuteCallback", 0x0086u, 0x0000u, "200001"},
    {0x06003FC4u, "System.Threading.CancellationTokenSource+CallbackNode+<>c", ".cctor", 0x1891u, 0x0000u, "000001"},
    {0x06003FC5u, "System.Threading.CancellationTokenSource+CallbackNode+<>c", ".ctor", 0x1886u, 0x0000u, "200001"},
    {0x06003FC6u, "System.Threading.CancellationTokenSource+CallbackNode+<>c", "<ExecuteCallback>b__9_0", 0x0083u, 0x0000u, "2001011c"},
    {0x06003FC7u, "System.Threading.CancellationTokenSource+<>c", ".cctor", 0x1891u, 0x0000u, "000001"},
    {0x06003FC8u, "System.Threading.CancellationTokenSource+<>c", ".ctor", 0x1886u, 0x0000u, "200001"},
    {0x06003FCAu, "System.Threading.CancellationTokenSource+<>c", "<ExecuteCallbackHandlers>b__36_0", 0x0083u, 0x0000u, "2001011c"},
    {0x06003FEBu, "System.Threading.ExecutionContext", ".ctor", 0x1881u, 0x0000u, "200001"},
    {0x06003FEEu, "System.Threading.ExecutionContext", "Capture", 0x0096u, 0x0000u, "0000128f04"},
    {0x06003FF4u, "System.Threading.ExecutionContext", "get_HasChangeNotifications", 0x0883u, 0x0000u, "200002"},
    {0x06003FF7u, "System.Threading.ExecutionContext", "RunInternal", 0x0093u, 0x0000u, "000301128f04128f001c"},
    {0x06003FFCu, "System.Threading.ExecutionContext", "RestoreChangedContextToThread", 0x0093u, 0x0000u, "000301128e5c128f04128f04"},
    {0x06004004u, "System.Threading.ExecutionContext", ".cctor", 0x1891u, 0x0000u, "000001"},
    {0x0600807Eu, "System.Runtime.ExceptionServices.ExceptionDispatchInfo", ".ctor", 0x1881u, 0x0000u, "20010112824c"},
    {0x0600807Fu, "System.Runtime.ExceptionServices.ExceptionDispatchInfo", "Capture", 0x0096u, 0x0000u, "0001129bc412824c"},
    {0x06008081u, "System.Runtime.ExceptionServices.ExceptionDispatchInfo", "Throw", 0x0086u, 0x0000u, "200001"},
    {0x06008146u, "System.Runtime.CompilerServices.MethodTable", "get_HasFinalizer", 0x0886u, 0x0000u, "200002"},
};

constexpr CancelMethodSpec cancel_services[] = {
    {0x06000548u, "System.Environment", "get_CurrentManagedThreadId", 0x0896u, 0x1000u, "000008"},
    {0x060005A1u, "System.Exception", "RestoreDispatchState", 0x0083u, 0x0000u, "20010110118254"},
    {0x060005A7u, "System.Exception", "CaptureDispatchState", 0x0083u, 0x0000u, "2000118254"},
    {0x060005E7u, "System.GC", "SuppressFinalizeInternal", 0x0091u, 0x1000u, "0001011c"},
    {0x06000B91u, "System.Action", "Invoke", 0x01C6u, 0x0003u, "200001"},
    {0x06000B94u, "System.Action`1", ".ctor", 0x1886u, 0x0003u, "2002011c18"},
    {0x06000B95u, "System.Action`1", "Invoke", 0x01C6u, 0x0003u, "2001011300"},
    {0x06000B99u, "System.Action`2", "Invoke", 0x01C6u, 0x0003u, "20020113001301"},
    {0x06001F56u, "System.SR", "GetResourceString", 0x0093u, 0x0000u, "00010e0e"},
    {0x06003DFAu, "System.Threading.Interlocked", "Exchange", 0x0096u, 0x0100u, "00020a100a0a"},
    {0x06003E16u, "System.Threading.Interlocked", "Exchange", 0x0096u, 0x0100u, "1001021e00101e001e00"},
    {0x06003E21u, "System.Threading.Interlocked", "CompareExchange", 0x0096u, 0x0100u, "1001031e00101e001e001e00"},
    {0x06003EA9u, "System.Threading.Thread", "get_CurrentThread", 0x0896u, 0x0000u, "0000128e5c"},
    {0x06003F8Fu, "System.Threading.CancellationTokenSource", "TimerCallback", 0x0091u, 0x0000u, "0001011c"},
    {0x06003FE7u, "System.Threading.ContextCallback", ".ctor", 0x1886u, 0x0003u, "2002011c18"},
    {0x06003FE8u, "System.Threading.ContextCallback", "Invoke", 0x01C6u, 0x0003u, "2001011c"},
    {0x06004155u, "System.Threading.SendOrPostCallback", ".ctor", 0x1886u, 0x0003u, "2002011c18"},
    {0x06004156u, "System.Threading.SendOrPostCallback", "Invoke", 0x01C6u, 0x0003u, "2001011c"},
    {0x0600426Eu, "System.Threading.TimerCallback", ".ctor", 0x1886u, 0x0003u, "2002011c18"},
    {0x060042CBu, "System.Threading.Volatile", "Read", 0x0096u, 0x0000u, "00010a100a"},
    {0x060042DBu, "System.Threading.Volatile", "Read", 0x0096u, 0x0000u, "1001011e00101e00"},
    {0x06008108u, "System.Runtime.CompilerServices.RuntimeHelpers", "GetHashCode", 0x0096u, 0x0000u, "0001081c"},
    {0x0600811Bu, "System.Runtime.CompilerServices.RuntimeHelpers", "GetMethodTable", 0x0093u, 0x0000u, "00010f119c341c"},
    {0x0600A440u, "System.Collections.Generic.List`1", ".ctor", 0x1886u, 0x0000u, "200001"},
    {0x0600A442u, "System.Collections.Generic.List`1", ".ctor", 0x1886u, 0x0000u, "2001011512ab24011300"},
    {0x0600A450u, "System.Collections.Generic.List`1", "Add", 0x01E6u, 0x0100u, "2001011300"},
    {0x0600A489u, "System.Collections.Generic.List`1", "ToArray", 0x0086u, 0x0000u, "20001d1300"},
};

bool match_hex(const uint8_t* bytes, size_t size, const char* hex) {
    const size_t n = std::strlen(hex);
    if (n != size * 2) return false;
    constexpr char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < size; ++i) {
        if (digits[bytes[i] >> 4] != hex[i * 2] || digits[bytes[i] & 15] != hex[i * 2 + 1]) return false;
    }
    return true;
}

uint16_t read_u16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}

uint32_t read_u32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

uint32_t read_local_count(const Module& core, uint32_t sig_token) {
    if (!sig_token) return 0;
    const auto rid = sig_token & 0xffffffu;
    if ((sig_token >> 24) != 17 || !rid || rid > core.tables.count(17))
        throw metadata::ParseError{5, 0, "invalid cancellation local signature"};
    const auto blob = core.tables.blob(core.tables.get(17, rid, 0));
    if (blob.offset > core.image.bytes.size() || blob.size > core.image.bytes.size() - blob.offset ||
        blob.size < 2 || core.image.bytes[blob.offset] != 0x07u)
        throw metadata::ParseError{5, 0, "malformed cancellation local signature"};
    const uint8_t b = core.image.bytes[blob.offset + 1];
    if ((b & 0x80u) != 0) throw metadata::ParseError{5, 0, "unexpected large cancellation locals"};
    return b;
}

std::vector<LinkedCancellation::Handler> parse_eh(const Module& core, const Method& m) {
    std::vector<LinkedCancellation::Handler> out;
    if (!m.has_sections) return out;
    const auto& bytes = core.image.bytes;
    if (m.body_offset > bytes.size() || m.body_size > bytes.size() - m.body_offset)
        throw metadata::ParseError{5, 0, "invalid cancellation EH body"};
    const auto end = m.body_offset + m.body_size;
    const auto code_end = m.il_offset + m.il_size;
    const auto pad = (4u - (code_end & 3u)) & 3u;
    if (code_end > end || end - code_end < pad + 4)
        throw metadata::ParseError{5, 0, "missing cancellation EH section"};
    size_t pos = code_end + pad;
    while (pos < end) {
        if (end - pos < 4) throw metadata::ParseError{5, 0, "truncated cancellation EH header"};
        const uint8_t kind = bytes[pos];
        if ((kind & 0x3fu) != 1u) throw metadata::ParseError{5, 0, "unsupported cancellation section"};
        const bool fat = (kind & 0x40u) != 0;
        const bool more = (kind & 0x80u) != 0;
        size_t sec_size = 0;
        if (fat) {
            sec_size = static_cast<size_t>(bytes[pos + 1]) | (static_cast<size_t>(bytes[pos + 2]) << 8) |
                       (static_cast<size_t>(bytes[pos + 3]) << 16);
        } else {
            sec_size = bytes[pos + 1];
        }
        if (sec_size < 4 || sec_size > end - pos)
            throw metadata::ParseError{5, 0, "invalid cancellation EH size"};
        const size_t stride = fat ? 24u : 12u;
        if ((sec_size - 4u) % stride != 0)
            throw metadata::ParseError{5, 0, "misaligned cancellation EH clauses"};
        const size_t count = (sec_size - 4u) / stride;
        size_t p = pos + 4u;
        for (size_t i = 0; i < count; ++i, p += stride) {
            LinkedCancellation::Handler h{};
            if (fat) {
                h.flags = read_u32(bytes.data() + p);
                h.try_start = read_u32(bytes.data() + p + 4);
                h.try_end = h.try_start + read_u32(bytes.data() + p + 8);
                h.handler_start = read_u32(bytes.data() + p + 12);
                h.handler_end = h.handler_start + read_u32(bytes.data() + p + 16);
                h.filter_or_type = read_u32(bytes.data() + p + 20);
            } else {
                h.flags = read_u16(bytes.data() + p);
                h.try_start = read_u16(bytes.data() + p + 2);
                h.try_end = h.try_start + bytes[p + 4];
                h.handler_start = read_u16(bytes.data() + p + 5);
                h.handler_end = h.handler_start + bytes[p + 7];
                h.filter_or_type = read_u32(bytes.data() + p + 8);
            }
            if ((h.flags != 0 && h.flags != 1 && h.flags != 2) ||
                h.try_start >= h.try_end || h.try_end > m.il_size ||
                h.handler_start >= h.handler_end || h.handler_end > m.il_size)
                throw metadata::ParseError{5, 0, "invalid cancellation EH range"};
            out.push_back(h);
        }
        if (!more) break;
        pos += (sec_size + 3u) & ~size_t{3u};
    }
    return out;
}

const Method& verify_method_spec(const Module& core, const CancelMethodSpec& spec, bool require_il) {
    const auto rid = spec.token & 0xffffffu;
    if ((spec.token >> 24) != 6 || !rid || rid > core.image.methods.size())
        throw metadata::ParseError{5, 0, "missing cancellation CoreLib method"};
    const auto& m = core.image.methods[rid - 1];
    if (m.token != spec.token || m.type != spec.type || m.name != spec.name ||
        m.flags != spec.flags || m.impl_flags != spec.impl ||
        m.signature_offset > core.image.bytes.size() ||
        m.signature_size > core.image.bytes.size() - m.signature_offset ||
        !match_hex(core.image.bytes.data() + m.signature_offset, m.signature_size, spec.signature))
        throw metadata::ParseError{5, 0, "mismatched cancellation CoreLib metadata"};
    if (require_il) {
        if (!m.rva || !m.il_size || m.il_offset > core.image.bytes.size() ||
            m.il_size > core.image.bytes.size() - m.il_offset)
            throw metadata::ParseError{5, 0, "missing cancellation CoreLib IL body"};
    }
    return m;
}

void validate_body_il(const Module& core, const LinkedCancellation::Body& body,
                      const metadata::UserStringHeap& heap,
                      std::map<uint32_t, std::u16string>& literals) {
    const auto& code = body.code;
    const size_t n = code.size();
    std::set<uint32_t> offsets;
    std::vector<uint32_t> targets;
    size_t i = 0;
    while (i < n) {
        offsets.insert(static_cast<uint32_t>(i));
        uint16_t op = code[i++];
        if (op == 0xFEu) {
            if (i >= n) throw metadata::ParseError{5, 0, "truncated cancellation prefix opcode"};
            op = static_cast<uint16_t>(0xFE00u | code[i++]);
        }
        auto need = [&](size_t k) {
            if (k > n - i) throw metadata::ParseError{5, 0, "truncated cancellation IL operand"};
        };
        switch (op) {
        case 0x00: case 0x02: case 0x03: case 0x04: case 0x05: case 0x06: case 0x07: case 0x08: case 0x09:
        case 0x0A: case 0x0B: case 0x0C: case 0x0D: case 0x14: case 0x15: case 0x16: case 0x17: case 0x18:
        case 0x25: case 0x26: case 0x2A: case 0x4C: case 0x58: case 0x5F: case 0x61: case 0x63: case 0x69:
        case 0x6A: case 0x7A: case 0x8E: case 0x9A: case 0xA2: case 0xDC:
        case 0xFE01: case 0xFE03: case 0xFE11: case 0xFE13:
            break;
        case 0x0E: case 0x0F: case 0x10: case 0x11: case 0x12: case 0x13: case 0x1F:
            need(1);
            i += 1;
            break;
        case 0x2B: case 0x2C: case 0x2D: case 0x2E: case 0x32: case 0x33: case 0xDE: {
            need(1);
            const int8_t rel = static_cast<int8_t>(code[i]);
            i += 1;
            const int64_t dst = static_cast<int64_t>(i) + rel;
            if (dst < 0 || static_cast<size_t>(dst) >= n)
                throw metadata::ParseError{5, 0, "invalid cancellation short branch"};
            targets.push_back(static_cast<uint32_t>(dst));
            break;
        }
        case 0x20:
            need(4);
            i += 4;
            break;
        case 0x38: case 0x39: case 0x3A: case 0xDD: {
            need(4);
            const int32_t rel = static_cast<int32_t>(read_u32(code.data() + i));
            i += 4;
            const int64_t dst = static_cast<int64_t>(i) + rel;
            if (dst < 0 || static_cast<size_t>(dst) >= n)
                throw metadata::ParseError{5, 0, "invalid cancellation branch"};
            targets.push_back(static_cast<uint32_t>(dst));
            break;
        }
        case 0x45: {
            need(4);
            const uint32_t count = read_u32(code.data() + i);
            i += 4;
            if (count > 256 || count * 4u > n - i)
                throw metadata::ParseError{5, 0, "invalid cancellation switch"};
            const size_t base = i + count * 4u;
            for (uint32_t k = 0; k < count; ++k) {
                const int32_t rel = static_cast<int32_t>(read_u32(code.data() + i + k * 4u));
                const int64_t dst = static_cast<int64_t>(base) + rel;
                if (dst < 0 || static_cast<size_t>(dst) >= n)
                    throw metadata::ParseError{5, 0, "invalid cancellation switch target"};
                targets.push_back(static_cast<uint32_t>(dst));
            }
            i = base;
            break;
        }
        case 0x28: case 0x6F: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75:
        case 0x7B: case 0x7C: case 0x7D: case 0x7E: case 0x80: case 0x8D:
        case 0xFE06: case 0xFE15: {
            need(4);
            const uint32_t tok = read_u32(code.data() + i);
            i += 4;
            if (op == 0x72) {
                if (!literals.count(tok)) {
                    literals.emplace(tok, heap.read_with_control_flags(tok, 0, 1024));
                }
            } else if ((tok >> 24) == 4) {
                const auto rid = tok & 0xffffffu;
                if (!rid || rid > core.tables.count(4))
                    throw metadata::ParseError{5, 0, "invalid cancellation field token"};
            } else if ((tok >> 24) == 6) {
                const auto rid = tok & 0xffffffu;
                if (!rid || rid > core.image.methods.size())
                    throw metadata::ParseError{5, 0, "invalid cancellation method token"};
            } else if ((tok >> 24) == 10) {
                const auto rid = tok & 0xffffffu;
                if (!rid || rid > core.tables.count(10))
                    throw metadata::ParseError{5, 0, "invalid cancellation memberref token"};
            } else if ((tok >> 24) == 43) {
                const auto rid = tok & 0xffffffu;
                if (!rid || rid > core.tables.count(43))
                    throw metadata::ParseError{5, 0, "invalid cancellation methodspec token"};
            } else if ((tok >> 24) == 2) {
                const auto rid = tok & 0xffffffu;
                if (!rid || rid > core.tables.count(2))
                    throw metadata::ParseError{5, 0, "invalid cancellation typedef token"};
            } else if ((tok >> 24) == 27) {
                const auto rid = tok & 0xffffffu;
                if (!rid || rid > core.tables.count(27))
                    throw metadata::ParseError{5, 0, "invalid cancellation typespec token"};
            } else {
                throw metadata::ParseError{5, 0, "unexpected cancellation token kind"};
            }
            break;
        }
        default:
            throw metadata::ParseError{5, 0, "unsupported cancellation CoreLib opcode"};
        }
    }
    for (const auto dst : targets) {
        if (!offsets.count(dst)) throw metadata::ParseError{5, 0, "misaligned cancellation branch"};
    }
    for (const auto& h : body.handlers) {
        if (!offsets.count(h.try_start) || !offsets.count(h.handler_start))
            throw metadata::ParseError{5, 0, "misaligned cancellation EH boundary"};
        if (h.flags == 1 && !offsets.count(h.filter_or_type))
            throw metadata::ParseError{5, 0, "misaligned cancellation EH filter"};
    }
}

bool same_signature(const Signature& a, const Signature& b) noexcept {
    return a.instance == b.instance && a.result == b.result && a.parameters == b.parameters;
}

}  // namespace

const LinkedCancellation::Body* LinkedCancellation::Graph::find(uint32_t token) const noexcept {
    const auto it = std::lower_bound(bodies.begin(), bodies.end(), token,
        [](const Body& b, uint32_t t) { return b.token < t; });
    return it != bodies.end() && it->token == token ? &(*it) : nullptr;
}

const Method* LinkedCancellation::Graph::service(uint32_t token) const noexcept {
    const auto it = std::lower_bound(services.begin(), services.end(), token,
        [](const Method* m, uint32_t t) { return m->token < t; });
    return it != services.end() && (*it)->token == token ? *it : nullptr;
}

const Method* LinkedCancellation::Graph::method(uint32_t token) const noexcept {
    if (const auto* b = find(token)) return b->method;
    return service(token);
}

bool LinkedCancellation::constrained_candidate(const Call& call) {
    if (call.builtin != Builtin::Ambient) return false;
    const auto op = static_cast<ambient::Op>(call.id);
    if (call.owner == ambient::cancel) return op == ambient::Op::Hash;
    if (call.owner == ambient::registration) return op == ambient::Op::Hash || op == ambient::Op::Dispose;
    return false;
}

bool LinkedCancellation::dispose_interface_candidate(const Call& call) {
    return call.builtin == Builtin::Observer && call.owner == Type{Kind::Object, 0xfd000003u} &&
           call.signature.instance && call.signature.parameters.empty() && call.signature.result.kind == Kind::Void;
}

bool LinkedCancellation::candidate(const Module& module, const Call& call) {
    if (call.builtin == Builtin::ExceptionExtra) {
        switch (static_cast<ExceptionOp>(call.id)) {
        case ExceptionOp::TokenCtor:
        case ExceptionOp::TokenNone:
        case ExceptionOp::TokenRequested:
        case ExceptionOp::TokenState:
        case ExceptionOp::TokenEquals:
        case ExceptionOp::TokenEqual:
        case ExceptionOp::TokenUnequal:
        case ExceptionOp::TokenThrow:
        case ExceptionOp::SourceToken:
        case ExceptionOp::SourceState:
        case ExceptionOp::SourceReset:
        case ExceptionOp::SourceDispose:
        case ExceptionOp::SourceCancel:
        case ExceptionOp::SourceLink:
            return true;
        case ExceptionOp::TokenRead:
            return call.owner.kind == Kind::Exception && (call.owner.token >> 24) == 1 &&
                   runtime_type(module, call.owner.token & 0xffffffu, "OperationCanceledException");
        default:
            return false;
        }
    }
    if (call.builtin == Builtin::ExceptionEventCtor) {
        return static_cast<ExceptionOp>(call.id) == ExceptionOp::SourceCtor;
    }
    if (call.builtin == Builtin::ExceptionCtor) {
        if (call.owner.kind != Kind::Exception || (call.owner.token >> 24) != 1 ||
            !runtime_type(module, call.owner.token & 0xffffffu, "OperationCanceledException"))
            return false;
        return call.id == 0 || static_cast<ExceptionOp>(call.id) == ExceptionOp::Canceled;
    }
    if (call.builtin == Builtin::Ambient) {
        const auto op = static_cast<ambient::Op>(call.id);
        if (call.owner == ambient::cancel) {
            return op == ambient::Op::Hash || op == ambient::Op::Register ||
                   op == ambient::Op::RegisterState || op == ambient::Op::RegisterUnsafe;
        }
        if (call.owner == ambient::registration) {
            return op == ambient::Op::Token || op == ambient::Op::Unregister ||
                   op == ambient::Op::Dispose || op == ambient::Op::DisposeAsync ||
                   op == ambient::Op::Equal || op == ambient::Op::Hash;
        }
        if (!call.signature.instance && call.signature.parameters.size() == 2 &&
            call.signature.parameters[0] == ambient::registration &&
            (op == ambient::Op::Equal || op == ambient::Op::NotEqual)) {
            return true;
        }
    }
    return false;
}

LinkedCancellation::Entry LinkedCancellation::entry_for_token(uint32_t token) noexcept {
    switch (token) {
    case 0x06003F6Bu: return Entry::TokenNone;
    case 0x06003F70u: return Entry::TokenCtorBool;
    case 0x06003F6Du: return Entry::TokenCanBeCanceled;
    case 0x06003F6Cu: return Entry::TokenIsCancellationRequested;
    case 0x06003F7Eu: return Entry::TokenThrowIfCancellationRequested;
    case 0x06003F79u: return Entry::TokenEquals;
    case 0x06003F7Cu: return Entry::TokenOpEquality;
    case 0x06003F7Du: return Entry::TokenOpInequality;
    case 0x06003F7Bu: return Entry::TokenGetHashCode;
    case 0x06003F71u: return Entry::TokenRegisterAction;
    case 0x06003F72u: return Entry::TokenRegisterActionSync;
    case 0x06003F73u: return Entry::TokenRegisterState;
    case 0x06003F75u: return Entry::TokenRegisterStateSync;
    case 0x06003F76u: return Entry::TokenUnsafeRegisterState;
    case 0x06003F94u: return Entry::SourceCtor;
    case 0x06003F92u: return Entry::SourceGetToken;
    case 0x06003F90u: return Entry::SourceIsCancellationRequested;
    case 0x06003F99u: return Entry::SourceCancel;
    case 0x06003F9Au: return Entry::SourceCancelThrow;
    case 0x06003FA0u: return Entry::SourceDispose;
    case 0x06003F9Fu: return Entry::SourceTryReset;
    case 0x06003FA8u: return Entry::SourceCreateLinked1;
    case 0x06003FA7u: return Entry::SourceCreateLinked2;
    case 0x06003F86u: return Entry::RegGetToken;
    case 0x06003F87u: return Entry::RegUnregister;
    case 0x06003F84u: return Entry::RegDispose;
    case 0x06003F85u: return Entry::RegDisposeAsync;
    case 0x06003F8Bu: return Entry::RegEquals;
    case 0x06003F88u: return Entry::RegOpEquality;
    case 0x06003F89u: return Entry::RegOpInequality;
    case 0x06003F8Cu: return Entry::RegGetHashCode;
    case 0x06001C21u: return Entry::OceGetToken;
    case 0x06001C23u: return Entry::OceCtor0;
    case 0x06001C24u: return Entry::OceCtorMsg;
    case 0x06001C25u: return Entry::OceCtorMsgInner;
    case 0x06001C26u: return Entry::OceCtorTok;
    case 0x06001C27u: return Entry::OceCtorMsgTok;
    case 0x06001C28u: return Entry::OceCtorMsgInnerTok;
    default: return Entry::Count;
    }
}

std::shared_ptr<const LinkedCancellation::Graph> LinkedCancellation::build(const Module& core) {
    auto graph = std::make_shared<Graph>();
    graph->core = &core;
    const metadata::UserStringHeap user_strings(core.pe);
    graph->bodies.reserve(sizeof(cancel_bodies) / sizeof(cancel_bodies[0]));
    for (const auto& spec : cancel_bodies) {
        const auto& m = verify_method_spec(core, spec, true);
        Body body;
        body.method = &m;
        body.token = m.token;
        body.local_count = read_local_count(core, m.local_signature);
        body.code.assign(core.image.bytes.begin() + static_cast<std::ptrdiff_t>(m.il_offset),
                         core.image.bytes.begin() + static_cast<std::ptrdiff_t>(m.il_offset + m.il_size));
        body.handlers = parse_eh(core, m);
        validate_body_il(core, body, user_strings, graph->literals);
        graph->bytes += body.code.size();
        graph->bodies.push_back(std::move(body));
    }
    std::sort(graph->bodies.begin(), graph->bodies.end(),
              [](const Body& a, const Body& b) { return a.token < b.token; });
    graph->services.reserve(sizeof(cancel_services) / sizeof(cancel_services[0]));
    for (const auto& spec : cancel_services) {
        const auto& m = verify_method_spec(core, spec, false);
        graph->services.push_back(&m);
    }
    std::sort(graph->services.begin(), graph->services.end(),
              [](const Method* a, const Method* b) { return a->token < b->token; });
    return graph;
}

LinkedCancellation::LinkedCancellation(std::shared_ptr<const Graph> graph, Entry entry,
                                       uint32_t target_token, const Call& call)
    : graph_(std::move(graph)), entry_(entry), target_token_(target_token),
      target_(graph_->find(target_token) ? graph_->find(target_token)->method : nullptr),
      builtin_(call.builtin), id_(call.id), owner_(call.owner), signature_(call.signature) {
    if (!target_ || entry_ == Entry::Count)
        throw metadata::ParseError{5, 0, "invalid cancellation entry target"};
}

bool LinkedCancellation::matches(const Call& call) const noexcept {
    return call.builtin == builtin_ && call.id == id_ && call.owner == owner_ &&
           same_signature(call.signature, signature_);
}

}  // namespace novaclr::vm::typed
