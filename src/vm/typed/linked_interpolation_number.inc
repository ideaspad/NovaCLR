// Closed instance execution for AppendFormatted<T>. Included only from
// linked_interpolation.cpp. This profile shares that file's image binding,
// lifetime, budgets and observation protocol. It contains no digit conversion
// or padding policy: those branches all come from the selected IL bodies.
#include "vm/typed/char_span.h"
#include "vm/typed/linked_string_construction.h"

#include <algorithm>
#include <tuple>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace novaclr::vm::typed {
namespace {

constexpr uint32_t generic_parameter = 0x1b00002b;
constexpr uint32_t int_type = 0x0200016e, long_type = 0x0200016f, char_type = 0x0200010b;
constexpr uint32_t value_type = 0x020000cf, span_type = 0x020001c0;
constexpr uint32_t enum_type = 0x0200008b, runtime_type_token = 0x020000b5;
constexpr uint32_t culture_type = 0x020002ac, info_type = 0x020002d9;
constexpr uint32_t ulong_type = 0x0200020a;
constexpr uint32_t wide_thresholds = 0x04002575, wide_lengths = 0x0400255a;
constexpr uint32_t count_digits_data = 0x04002570, log_data = 0x04002576;

constexpr uint32_t ascii_digits_data = 0x0400258a, number_initializer = 0x06001b72;
constexpr uint32_t negative_patterns = 0x040005a8, first_pattern_array = 0x040005a3;
constexpr uint32_t generic_type_parameter = 0x1b000004;
constexpr uint32_t byte_type = 0x02000109, bool_type = 0x02000107, double_type = 0x02000122;
constexpr uint32_t writer_span = 0x04000592, writer_provider = 0x04000593, writer_position = 0x04000594;
constexpr uint32_t writer_success = 0x04000595, writer_custom = 0x04000596;
constexpr uint32_t number_first = 0x040005ae, number_last = 0x040005b3;
constexpr uint32_t list_first = 0x0a002080, list_last = 0x0a002082;

// These are closed call edges within the SHA-bound implementation, never
// external token guesses. Generic method and type arguments are fixed to
// the handler's approved MethodSpec and Char. Boolean uses its constrained
// Object.ToString override. Char and the eight integers use ISpanFormattable.
struct PrimitiveReceiver {
    uint32_t type = 0;
    uint32_t try_format = 0;
    std::array<uint32_t, 4> text{}; // (), (string), (provider), (string, provider)
};

PrimitiveReceiver primitive_receiver(uint8_t tag) {
    switch (tag) {
    case 2: return {bool_type, 0};
    case 3: return {char_type, 0x06000e23};
    case 4: return {0x020001c4, 0x06001d04}; // SByte
    case 5: return {byte_type, 0x06000d90};
    case 6: return {0x0200016d, 0x060015d0}; // Int16
    case 7: return {0x02000208, 0x06002757}; // UInt16
    case 8: return {int_type, 0x06001662, {0x0600165e, 0x0600165f, 0x06001660, 0x06001661}};
    case 9: return {0x02000209, 0x060027e8, {0x060027e4, 0x060027e6, 0x060027e5, 0x060027e7}};
    case 10: return {long_type, 0x060016f4, {0x060016f0, 0x060016f2, 0x060016f1, 0x060016f3}};
    case 11: return {ulong_type, 0x06002879, {0x06002875, 0x06002877, 0x06002876, 0x06002878}};
    default: return {};
    }
}

PrimitiveReceiver primitive_receiver(const Function& fn) {
    return fn.storage.size() < 2 ? PrimitiveReceiver{} : primitive_receiver(fn.storage[1]);
}

uint32_t numeric_target(uint32_t operand, PrimitiveReceiver primitive) {
    const auto method = [](uint32_t row) { return 0x06000000u | row; };
    switch (operand) {
    // Virtual dispatch on an exact RuntimeType or boxed primitive. Constrained
    // static interface calls on Char resolve to Char's explicit methods.
    case 0x060007c3: return method(0x07c5);
    case 0x06000acd: return method(0x0880);
    case 0x06000ac7: return method(0x0882);
    case 0x06000b0d: return method(0x08c0);
    case 0x060018d5: return primitive.try_format;
    case 0x060006ef: return method(primitive.type == bool_type ? 0x0d57 : 0x09c5);
    case 0x060015a6: return method(0x37de); // Checked NumberFormatInfo receiver at dispatch.
    case 0x0a000436: return method(0x0ed2);
    case 0x0a0007bf: return method(0x0ed3);
    case 0x0a0007c0: return method(0x0ed4);

    // Span and tuple constructors, field accessors and copy helpers.
    case 0x0a00000c: return span_slice;
    case 0x0a000139: return method(0x1e8b);
    case 0x0a00013a: return method(0x1e79);
    case 0x0a0002ee: return method(0x1e7b);
    case 0x0a000764: return span_ctor;
    case 0x0a000056: return method(0x1cd6);
    case 0x0a000128: return method(0x1cdb);
    case 0x0a00003d: return method(0x1cea);
    case 0x0a000819: return read_only_ctor;
    case 0x2b0004b9: return method(0x8362);
    case 0x0a0001f5: case 0x0a0019d5: case 0x0a0019db: return read_only_ctor;
    case 0x0a000011: case 0x0a000443: return method(0x1cda);
    case 0x0a00002b: case 0x0a00043f: case 0x0a000763: return method(0x1e7a);
    case 0x0a00003c: case 0x0a000275: case 0x0a000444: case 0x0a001244: return method(0x1cd9);
    case 0x0a0000fa: case 0x0a000159: return method(0x2a7f);
    case 0x0a000212: return method(0x1e85);
    case 0x0a0007ab: return method(0x1e86);
    case 0x2b00015a: case 0x2b00029f: return method(0x7baf);
    case 0x2b00027e: return method(0x7bae);
    case 0x2b00042f: return method(0x7bac);
    case 0x2b0001c4: case 0x2b0004b7: return method(0x036b);
    case 0x2b0004d4: return method(0x1ebc);
    case 0x2b0009f2: case 0x2b0000b0: return method(0x812f);
    case 0x2b0009f0: return method(0x7baf);
    case 0x2b0009f1: return method(0x8364);

    // Integer text shares the primitive digit writers and the closed
    // ValueListBuilder<Char> implementation with span formatting.
    case 0x2b0001be: return method(0x8170);
    case 0x2b00044c: return method(0x1b0c);
    case 0x2b00044d: return method(0x1b03);
    case 0x2b00044f: return method(0x1b06);
    case 0x2b000451: return method(0x1b0b);
    case 0x2b000454: return method(0x1b1f);
    case 0x2b000456: return method(0x1b19);
    case 0x2b000458: return method(0x1b1c);
    case 0x2b00045a: return method(0x1b1e);
    case 0x2b000430: return method(0x1b5b);
    case 0x2b000431: return method(0x1b5c);
    case 0x0a000438: return method(0xa4e0);
    case 0x0a000439: return method(0xa4ec);
    case 0x0a00043a: return method(0xa4ee);
    case 0x0a000f8b: return method(0x1e89);

    // Handler, Number and NumberFormatInfo MethodSpecs.
    case 0x2b00019b: return method(0x8170);
    case 0x2b000429: return method(0x1a98);
    case 0x2b00042a: return method(0x1a99);
    case 0x2b00042c: case 0x2b00042d: return method(0x1a9b);
    case 0x2b0001d7: return method(0x82bc);
    case 0x2b000b4c: return method(0x82bd);
    case 0x2b00120e: case 0x2b00120f: return method(0x82bf);
    case 0x2b00023f: return method(0x1af4);
    case 0x2b0002ea: return method(0x1af2);
    case 0x2b00043f: return method(0x37bb);
    case 0x2b000440: return method(0x1b00);
    case 0x2b000441: return method(0x1b11);
    case 0x2b000442: return method(0x1b74);
    case 0x2b000443: return method(0x1b76);
    case 0x2b000300: return method(0x1af6);
    case 0x2b000605: return method(0x1af8);
    case 0x2b000444: return method(0x1b16);
    case 0x2b000445: return method(0x1b22);
    case 0x2b000446: return method(0x1b78);
    case 0x2b000447: return method(0x1b7a);
    case 0x2b000453: case 0x2b000455: return method(0x1b1f);
    case 0x2b000457: return method(0x1b19);
    case 0x2b000459: return method(0x1b1c);
    case 0x2b00045b: return method(0x1b1e);
    case 0x2b00049a: return method(0x1b23);
    case 0x2b00049b: return method(0x1b18);
    case 0x2b00049c: return method(0x1b1b);
    case 0x2b000497: return method(0x1b12);
    case 0x2b000498: return method(0x1b02);
    case 0x2b000499: return method(0x1b05);
    case 0x2b00044e: return method(0x1b03);
    case 0x2b000450: return method(0x1b06);
    case 0x2b000452: return method(0x1b0b);
    case 0x2b00027f: return method(0x1b08);
    case 0x2b000281: return method(0x1b0c);


    // NumberBuffer, ValueListBuilder<Char> and the nested byte conversion.
    case 0x0a000010: case 0x0a000437: return method(0x1e76);
    case 0x0a0000ba: case 0x0a000957: return method(0x1e79);
    case 0x0a000127: return method(0x1cdf);
    case 0x0a00024b: return method(0x16bb);
    case 0x0a00042e: return method(0xa4e5);
    case 0x0a00042f: return method(0xa4e9);
    case 0x0a000431: return method(0xa4e6);
    case 0x0a000432: return method(0x0ed1);
    case 0x0a00043b: return method(0xa4e0);
    case 0x0a00043d: return method(0xa4ed);
    case 0x0a00043e: return method(0xa4ee);
    case 0x0a000766: return method(0x1e87);
    case 0x0a0007a7: return method(0x1cda);
    case 0x0a000203: case 0x0a00081a: return method(0x1ce5);
    case 0x0a0007aa: return method(0x1ce6);
    case 0x0a000820: return method(0x1cd4);
    case 0x0a000826: return method(0x1cd9);
    case 0x0a001f67: return span_slice;
    case 0x0a001f6e: return method(0x1e8b);
    case 0x0a002085: return method(0xa4e7);
    case 0x0a002083: return method(0xa4ef);
    case 0x0a002084: return method(0xa4eb);
    case 0x0a002086: return method(0xa4ea);
    case 0x0a0001f1: case 0x0a002087: return method(0x39d8);
    case 0x0a0001f2: return method(0x3a16);
    case 0x0a0001f3: return method(0x3a17);
    case 0x0a00000d: return method(0x1e7f);
    // Virtual calls on ArrayPool<Char>.Shared have a checked concrete receiver.
    case 0x0a002089: return method(0x3a16);
    case 0x0a0010cf: return method(0x3a17);
    case 0x0a001b04: return method(0x1e7f);
    case 0x2b00088b: return method(0x0606);
    case 0x2b000171: return method(0x0615);
    case 0x2b000172: return method(0x83b6);
    case 0x2b00032b: return method(0x8361);
    // Closed SharedArrayPool<Char>, thread storage and ConditionalWeakTable.
    case 0x0a0010d0: return method(0x3a1a);
    case 0x0a0010d1: return method(0x39de);
    case 0x0a0010e3: return method(0x3a19);
    case 0x0a0010e4: return method(0x3a14);
    case 0x0a000009: return method(0x1e76);
    case 0x2b000002: return method(0x7bae);
    case 0x2b00088a: return method(0x3e21);
    case 0x2b00088e: return method(0x7ba9);
    case 0x2b00088f: return method(0x8363);
    case 0x2b000a6e: case 0x2b000204: return method(0x8362);
    case 0x2b000a67: return method(0x8383);
    case 0x2b000235: return method(0x8369);
    case 0x0a0010e9: return method(0x8231);
    case 0x0a0010ef: return method(0x822f);
    case 0x0a0010f0: return method(0x3a1c);
    case 0x0a0010ee: return method(0x1321);
    case 0x0a001b8a: return method(0x824b);
    case 0x0a001b8d: return method(0x8251);
    case 0x0a001b8e: return method(0x823f);
    case 0x0a001ba0: return method(0x824d);
    case 0x0a001ba2: return method(0x824f);
    case 0x0a001baf: return method(0x8259);
    case 0x0a000427: return method(0x7edb);
    case 0x2b000095: return method(0x83b6);
    case 0x2b000aa9: return method(0x8362);
    case 0x2b00088d: return method(0x3e16);
    case 0x2b000056: case 0x2b000a6f: return method(0x8369);
    case 0x06000acb: return method(0x08db);
    case 0x2b000032: return method(0x0cb1);
    case 0x2b0000a2: return method(0x7bae);
    case 0x2b0001bf: return method(0x8364);
    case 0x2b000432: return method(0x1b5b);
    case 0x2b000434: return method(0x1b0c);
    case 0x2b000483: return method(0x37c0);
    case 0x2b000484: return method(0x1b5e);
    case 0x2b000485: return method(0x1b60);
    case 0x2b000489: return method(0x37c3);
    case 0x2b0004a5: return method(0x835f);


    // Standard and custom numeric formats use the same private NumberBuffer.
    case 0x2b000482: return method(0x1b5d);
    case 0x2b000486: return method(0x1b61);
    case 0x2b000487: return method(0x1b63);
    case 0x2b000488: return method(0x1b64);
    case 0x2b00048d: return method(0x1b62);
    case 0x2b000472: return method(0x37cb);
    case 0x2b00048e: return method(0x379b);
    case 0x2b00048f: return method(0x37a6);
    case 0x2b000490: return method(0x37a9);
    case 0x2b000492: return method(0x37d0);
    case 0x2b000493: return method(0x37d3);
    case 0x2b00048a: return method(0x37d9);
    case 0x2b00048b: return method(0x37d6);
    case 0x2b00048c: return method(0x1b5f);
    case 0x2b000433: return method(0x1b5c);
    case 0x2b000006: return method(0x7baf);
    case 0x2b00032c: return method(0x7ba9);
    case 0x0a000430: return method(0x1cd6);
    case 0x0a000433: return method(0xa4e2);
    case 0x0a00044f: return method(0x0ed0);
    case 0x0a000099: return method(0x1e7a);
    case 0x0a00009a: return method(0x1e79);
    case 0x0a000130: return method(0x1e76);
    case 0x0a000765: case 0x0a0007fb: return method(0x1e86);
    case 0x0a0007fa: return method(0x1e7f);
    case 0x0a0007fc: return method(0xa4e8);
    case 0x0a000952: return method(0x1e74);

    // Runtime helpers and Unsafe operations.
    case 0x2b000055: case 0x2b000088: return method(0x8362);
    case 0x2b000038: return method(0x8363);
    case 0x2b00004a: case 0x2b0004b3: return method(0x8364);
    case 0x2b00002f: return method(0x8366);
    case 0x2b000033: return method(0x8367);
    case 0x2b000092: case 0x2b0004b4: return method(0x8134);
    case 0x2b000093: return method(0x8368);
    case 0x2b000094: return method(0x8381);
    case 0x2b000290: return method(0x8369);
    case 0x2b00121a: case 0x2b0001b9: case 0x2b00022a: case 0x2b00022b: case 0x2b00022c:
    case 0x2b0004e7: case 0x2b0004ea: return method(0x8379);
    case 0x2b000220: case 0x2b000221: case 0x2b000222: case 0x2b0004e8:
    case 0x2b0004eb: return method(0x837b);
    case 0x2b0004e9: return method(0x838c);
    case 0x2b000025: case 0x2b00117d: return method(0x835f);
    default: break;
    }
    if (operand >> 24 != 6) return 0;
    switch (operand & 0xffffffu) {
    case 0x1661: case 0x1af1: case 0x1af3: case 0x1af5: case 0x1af7:
    case 0x1afe: case 0x1aff: case 0x1b01: case 0x1b04: case 0x1b0d: case 0x1b0e:
    case 0x1b0f: case 0x1b10: case 0x1b14: case 0x1b15: case 0x1b17: case 0x1b1a:
    case 0x1b20: case 0x1b21: case 0x1b73: case 0x1b75: case 0x1b77: case 0x1b79:
    case 0x1b7f: case 0x37b9: case 0x09bc: case 0x0966: case 0x0965:
    case 0x09b9: case 0x0b36: case 0x1a17: case 0x1a97: case 0x1a9c: case 0x1aa2: case 0x1aa3: case 0x82c6:
    case 0x064e: case 0x1b13: case 0x1b1d: case 0x2899: case 0x28a6: case 0x2cf6: case 0x3d10:
    case 0x1b66: case 0x1b68: case 0x1b69: case 0x0e19:
    case 0x3797: case 0x37ae: case 0x37b2: case 0x37b4: case 0x37c1: case 0x37c4: case 0x37cc:
    case 0x0675: case 0x09e1: case 0x1ae6: case 0x1afd: case 0x1b07:
    case 0x1b65: case 0x1b67: case 0x1b81: case 0x1bca: case 0x1bcb: case 0x1bcc:
    case 0x37b0: case 0x37bc:
    case 0x035f: case 0x0369: case 0x05e0: case 0x064c: case 0x0667:
    case 0x06eb: case 0x06fc: case 0x06fd: case 0x0705: case 0x0706:
    case 0x071f: case 0x07c8: case 0x07ca: case 0x07dc: case 0x07f3: case 0x0acc:
    case 0x084d: case 0x09bf: case 0x09e2: case 0x0a81: case 0x0b35:
    case 0x0e2c: case 0x0e2f: case 0x0e35:
    case 0x194d: case 0x1ae5: case 0x1ae7: case 0x1af0: case 0x1b5a:
    case 0x1eab: case 0x2808: case 0x2815: case 0x2ceb:
    case 0x2cf5: case 0x2cf8: case 0x2cf9: case 0x2cfb: case 0x2e19:
    case 0x34ec: case 0x3795: case 0x37aa: case 0x37e3: case 0x3d11: case 0x3d12:
    case 0x06ed: case 0x0709: case 0x0895: case 0x0aca: case 0x0c99:
    case 0x137a: case 0x137c: case 0x3e0e: case 0x3e2f: case 0x3e36: case 0x3e38: case 0x3e3b:
    case 0x42ca: case 0x4d0f: case 0x4d1b: case 0x4e12: case 0x7aa2: case 0x7aa3:
    case 0x8106: case 0x8107: case 0x8108: case 0x812d: case 0x8135: case 0x8172: case 0x8178:
    case 0x05cb: case 0x83b5:
    case 0x008f: case 0x00bd: case 0x00be: case 0x00ce: case 0x00de: case 0x00e5:
    case 0x0553: case 0x09ae: case 0x1a5b:
    case 0x0144: case 0x014a: case 0x0555: case 0x058b: case 0x0673: case 0x09be: case 0x0d49:
    case 0x120d: case 0x120f: case 0x3a1f: case 0x3a20: case 0x3a21: case 0x3a23: case 0x3a24:
    case 0x3a26: case 0x3a27: case 0x3a28: case 0x3a29: case 0x3dff: case 0x3e00: case 0x3e2e:
    case 0x3eeb: case 0x3eed: case 0x417b: case 0x417c: case 0x417d: case 0x417e:
    case 0x7ad2: case 0x7b9b: case 0x7b9c: case 0x7f9e: case 0x99f2: case 0x99f3:
    case 0x3a1e: case 0x3a2b: case 0x3a2c: case 0x9afd:
    case 0x6c15: case 0x6c1e: case 0x7833: case 0x7835:
    case 0x814c: case 0x814f: case 0x8158: case 0x8166:
    case 0x80fa: case 0x811b: case 0x816b: case 0x816d: case 0x816e:
    case 0x065c: case 0x066d: case 0x067b: case 0x09b8:
    case 0x82b6: case 0x82bb: case 0x82c3: case 0x82ca: case 0x82cb: case 0x82cc: case 0x82cd: case 0x82ce:
    case 0x82c0: case 0x82c8: case 0x82c9: case 0x836f:
        return operand;
    default: return 0;
    }
}

bool numeric_service(uint32_t target) {
    switch (target) {
    // Native delegate, monitor, handle and runtime type services. Byte
    // Interlocked.Exchange has a recursive intrinsic body in this image.
    case 0x06001321: case 0x06003e0e: case 0x06003e2f: case 0x06003e38:
    case 0x06004d1b: case 0x06007aa3: case 0x06008106: case 0x06008107: case 0x06008178:
    case 0x0600008f: case 0x060000bd: case 0x060000be: case 0x060000ce:
    case 0x06000144: case 0x0600014a: case 0x06000553: case 0x06003e00: case 0x06007ad2:
    // Native memory move, metadata and exact method table handles.
    case 0x060005cb: case string_ctor: case 0x06000965:
    case 0x0600035f: case 0x060007f3: case 0x0600811b: case 0x06008158:
    // These intrinsics are self-calls in the portable image. This CPU
    // profile advertises no hardware intrinsics, selecting the scalar IL.
    case 0x06002e19: case 0x06006c15: case 0x06006c1e:
    case 0x06007ba9: case 0x06007833: case 0x06007835: case 0x06008134:
    // Unsafe stubs without a portable implementation.
    case 0x06008361:
    case 0x0600835f: case 0x06008362: case 0x06008363: case 0x06008364:
    case 0x06008366: case 0x06008367: case 0x06008368: case 0x0600836f:
    case 0x06008379: case 0x0600837b: case 0x06008381:
        return true;
    default: return false;
    }
}

}  // namespace

const Method& LinkedInterpolation::integer_target(const Module& core, const Method& selected,
                                                   const Call& binding, bool constrained) {
    // Reuse the handler's exact interface slot on the same pinned image.
    // A direct MemberRef must already resolve to that concrete method.
    check(known_image(core.image) && integer_try_format::candidate(binding), "unsupported integer formatter");
    const auto primitive = primitive_receiver(scalar_member_tag(binding));
    const bool returns_text = integer_try_format::text(binding);
    const auto& p = binding.signature.parameters;
    const auto shape = p.empty() ? 0u : p.size() == 2 ? 3u : p[0].kind == Kind::String ? 1u : 2u;
    const auto& target = definition(core.image, returns_text ? primitive.text[shape] : primitive.try_format);
    check(core.owners.at(target.token) == primitive.type && selected.name == target.name,
          "invalid integer formatting owner");
    if (constrained) {
        const auto signature = [&](const Method& method) {
            const auto blob = core.tables.blob(core.tables.get(6, method.token & 0xffffffu, 4));
            check(blob.offset == method.signature_offset && blob.size == method.signature_size,
                  "inconsistent integer formatting signature");
            return core.image.bytes.data() + blob.offset;
        };
        const bool slot = returns_text
            ? (shape == 0 && selected.type == "System.Object" && selected.token == 0x060006ef) ||
              (shape == 3 && selected.type == "System.IFormattable" && selected.token == 0x060015a7)
            : selected.type == "System.ISpanFormattable" && selected.token == 0x060018d5 &&
              numeric_target(selected.token, primitive) == target.token;
        check(slot &&
              selected.signature_size == target.signature_size &&
              !std::memcmp(signature(selected), signature(target), target.signature_size),
              "invalid integer formatting interface slot");
    } else check(selected.token == target.token, "invalid integer formatting overload");
    return target;
}

void LinkedInterpolation::prepare_numeric(const Module& core, const Method& target) {
    const auto prior = methods_.find(target.token);
    if (prior != methods_.end() && prior->second.method) return;
    const auto& tables = core.tables;
    const auto row = target.token & 0xffffffu;
    const auto blob = tables.blob(tables.get(6, row, 4));
    check(tables.get(6, row, 0) == target.rva && tables.get(6, row, 1) == target.impl_flags &&
          tables.get(6, row, 2) == target.flags && tables.string(tables.get(6, row, 3)) == target.name &&
          blob.offset == target.signature_offset && blob.size == target.signature_size,
          "inconsistent number method");
    if (numeric_service(target.token)) return;
    check((!target.has_sections || target.token == 0x06008231) &&
          target.max_stack <= 16 && target.local_count <= 40 &&
          target.parameter_count <= 6 && target.il_size && target.il_size <= 4096,
          "unsupported interpolation number body");
    auto& fn = methods_[target.token];
    fn.method = &target;
    fn.origin = &image_;
    fn.owner = core.owners.at(target.token);
    decode(core, fn);
    if (target.has_sections) {
        decode_handlers(core, fn);
        check(fn.handlers.size() == 1 && !fn.handlers[0].catch_type && !fn.handlers[0].fault &&
              fn.handlers[0].filter == UINT32_MAX, "invalid weak table finally");
    }
    bytes_ += target.il_size;
    const auto primitive = primitive_receiver(methods_.at(entry_.token));
    for (const auto& ins : fn.code) {
        if (ins.op == 0x72 && !literals_.count(ins.operand)) {
            // This graph is constructed only after known_image and the linked
            // owner check. Its producer uses the non-ASCII/control convention.
            auto value = metadata::UserStringHeap(core.pe).read_with_control_flags(
                ins.operand, target.il_offset + ins.il + 1, 4096);
            bytes_ += value.size() * 2;
            literals_.emplace(ins.operand, std::move(value));
        }
        if (ins.op == 0x7e && ins.operand == 0x04000264)
            prepare_numeric(core, definition(image_, 0x0600058f));
        if (ins.op == 0x7e && (ins.operand == 0x04000c01 || ins.operand == 0x04000c02))
            prepare_numeric(core, definition(image_, 0x06003a2a));
        if (ins.op == 0x7e && ins.operand == 0x04000d95)
            prepare_numeric(core, definition(image_, 0x0600417f));
        if (ins.op == 0x7e && ins.operand == 0x040020a4)
            prepare_numeric(core, definition(image_, 0x060099f4));
        if (ins.op == 0x7e && ins.operand == 0x0a0010cb)
            prepare_numeric(core, definition(image_, 0x060039df));
        if (ins.op == 0x7e && ins.operand == 0x0a0010ec)
            prepare_numeric(core, definition(image_, 0x06003a1b));
        if (ins.op == 0x7e && ins.operand >= first_pattern_array && ins.operand <= negative_patterns)
            prepare_numeric(core, definition(image_, number_initializer));
        if (ins.op == 0x7f && ins.operand == ascii_digits_data && !initializers_.count(ascii_digits_data)) {
            initializers_[ascii_digits_data] = metadata::read_core_byte_data(core.pe, tables, ascii_digits_data, 201);
            bytes_ += initializers_[ascii_digits_data].size();
        }
        if (ins.op == 0x7f && ins.operand == log_data && !initializers_.count(log_data)) {
            initializers_[log_data] = metadata::read_core_byte_data(core.pe, tables, log_data, 32);
            bytes_ += initializers_[log_data].size();
        }
        if (ins.op == 0x7f && ins.operand == wide_lengths && !initializers_.count(wide_lengths)) {
            initializers_[wide_lengths] = metadata::read_core_byte_data(core.pe, tables, wide_lengths, 64);
            bytes_ += initializers_[wide_lengths].size();
        }
        if (ins.op == 0xd0 && ins.operand == wide_thresholds && !initializers_.count(wide_thresholds)) {
            initializers_[wide_thresholds] = metadata::read_core_u64_bytes(core.pe, tables, wide_thresholds, 21);
            bytes_ += initializers_[wide_thresholds].size();
        }
        if (ins.op == 0xd0 && ins.operand == count_digits_data && !initializers_.count(count_digits_data)) {
            initializers_[count_digits_data] = metadata::read_core_u64_bytes(core.pe, tables, count_digits_data, 32);
            bytes_ += initializers_[count_digits_data].size();
        }
        if (ins.op != 0x28 && ins.op != 0x6f && ins.op != 0x73) continue;
        if (ins.operand == 0x0a0007bf) prepare_numeric(core, definition(image_, 0x06000e08));
        if (ins.operand == 0x0a0007c0) prepare_numeric(core, definition(image_, 0x06000e09));
        if (ins.constraint == 0x1b00000b && ins.operand == 0x060006ef) {
            prepare_numeric(core, definition(image_, 0x06001ce8));
            continue;
        }
        if (target.token == 0x0600058b && ins.operand == 0x060006ef) {
            prepare_numeric(core, definition(image_, 0x06001e8a));
            continue;
        }
        if (const auto next = numeric_target(ins.operand, primitive))
            prepare_numeric(core, definition(image_, next));
    }
}

struct LinkedInterpolation::PoolState {
    enum class Role {
        Empty, I4, I8, Slot, Handler, Box, Span, Pointer, Block, Pair, String, Provider, Null,
        Type, TypeHandle, Handle, Table, Auxiliary, ExposedType, FieldHandle, FieldInfo, Field,
        Record, Groups, Array, IntArray, CharArray, Pool, Partitions, Events,
        Buckets, BucketAddress, BucketValue, SlotPointer, StackHandle,
        Registry, Container, Gate, Keys, Entries, KeyAddress, EntryAddress,
        DelegateTarget, MethodPointer, Delegate, Callback, WeakHandle, DependentHandle,
        PartitionSet, Partition, Rows, Spill, SpillAddress, Processor, IgnoredResult, R8, WidePair
    };
    struct Word {
        Role role = Role::Empty;
        uint64_t bits = 0;
        uint32_t id = 0;
        uint32_t count = 0;
        uint32_t scale = 1;
        Word* slot = nullptr; // Only within the current synchronous nested evaluation.
    };
    // One thread, registry and trimming registration per execution. References
    // kept in the heap never contain addresses into an evaluator stack.
    std::map<uint32_t, Word> roots;
    std::map<std::tuple<Role, uint32_t, uint32_t>, Word> fields;
    std::map<uint32_t, std::vector<Word>> references;
    uint32_t last_error = 0, pinvoke_error = 0;
    size_t reference_count = 0;
    std::vector<Word> keys;
    // This synchronous projection permits one monitor at a time. Retain
    // the receiver identity so a partition cannot release another gate.
    Role monitor_role = Role::Empty;
    uint32_t monitor_id = 0;
    bool entered() const { return monitor_role != Role::Empty; }
    void detach_monitor() {
        monitor_role = Role::Empty;
        monitor_id = 0;
    }
    uint32_t bucket_hash = 0;
    uint32_t next_handle = 0;
    Word weak_target{}, dependent_key{}, dependent_value{};
};

struct LinkedInterpolation::NumericRun {
    using Role = PoolState::Role;
    using Word = PoolState::Word;
    using Arguments = std::array<Word, 7>;
    static constexpr uint32_t output_id = UINT32_MAX;
    const LinkedInterpolation& graph;
    StringPool& strings;
    uint64_t& fuel;
    BuilderObserver observer;
    const uint32_t provider;
    const uint32_t written;
    const uint32_t limit;
    uint32_t position;
    std::u16string appended;
    NumberStatics& statics;
    bool success = false;
    const PrimitiveReceiver primitive = primitive_receiver(graph.methods_.at(graph.entry_.token));
    std::array<uint8_t, 64> block{};
    uint64_t generation = 0;
    uint32_t method = 0;
    uint32_t offset = 0;


    // Bounded localloc and temporary Int32 array regions. Byte output and the
    // ValueListBuilder scratch span remain distinct from all caller strings.
    std::array<std::vector<uint8_t>, 8> temporary{};
    std::array<Word, number_last - number_first + 1> number_fields{};
    std::array<Word, list_last - list_first + 1> list_fields{};
    uint32_t region_count = 0;
    uint32_t array_count = 0;
    static constexpr uint32_t first_region = output_id - 8;
    static constexpr uint32_t input_id = first_region - 1;
    std::u16string_view input_text{};
    uint32_t destination_start = 0;
    bool shared = false;
    // The allocation belongs to this invocation. Only its managed number
    // helper can initialize it through GetPinnableReference and publish it.
    LinkedStringConstruction pending{};
    uint32_t allocating_method = 0;
    // Grow can hold both its old and new buffers until CopyTo completes.
    // The IL owns the pool policy. These generation tags are references
    // valid only between Rent's return and Return's completion.
    struct Lease { uint32_t owner = 0; uint32_t tag = 0; };
    // A numeric formatting temporary can grow while the handler itself
    // already owns a rental. Keep those references and their epochs separate.
    std::array<Lease, 3> leases{};
    bool bitcast_byte_source = false;
    Word handler_array{Role::Null};
    Word handler_span{};
    uint32_t initial_owner = 0, initial_start = 0, imported_ticket = 0;
    static constexpr uint32_t lease_base = 0x80000000u;
    uint32_t next_tag = lease_base;
    static bool pooled(uint32_t id) {
        return id >= lease_base && id < input_id;
    }
    uint32_t owner_of(uint32_t id) const {
        for (const auto& slot : leases)
            if (slot.owner && slot.tag == id) return slot.owner;
        fail(3, "invalid interpolation buffer lease");
    }
    Word array_value(uint32_t owner) const {
        if (!owner) return {Role::Null};
        return {Role::CharArray, owner, 0, statics.characters.size(owner), 2};
    }
    Word new_char_array(uint32_t length) const {
        try {
            return array_value(statics.characters.create(static_cast<int32_t>(length)));
        } catch (const StorageError& error) {
            fail(error.status, error.reason);
        }
    }
    void acquire(Word& array) {
        require(array.role == Role::CharArray && array.bits && !array.id && next_tag < input_id);
        for (const auto& slot : leases) require(slot.owner != array.bits);
        for (auto& slot : leases) {
            if (slot.owner) continue;
            array.id = next_tag++;
            slot = {static_cast<uint32_t>(array.bits), array.id};
            return;
        }
        fail(7, "interpolation concurrent buffer limit");
    }
    void release(Word array) {
        for (auto& slot : leases) {
            if (slot.tag != array.id) continue;
            require(slot.owner && slot.owner == array.bits);
            slot = {};
            return;
        }
        fail(3, "invalid interpolation buffer return");
    }
    void require_released() const {
        for (const auto& slot : leases) require(!slot.owner);
    }
    void export_buffer(Buffer& buffer) {
        if (handler_array.role == Role::CharArray) {
            const auto owner = owner_of(handler_array.id);
            require(handler_span.id == handler_array.id && handler_array.bits == owner);
            if (owner != buffer.owner) {
                if (statics.last_ticket >= empty_buffer - 1) fail(7, "interpolation ticket limit");
                require(!imported_ticket);
                buffer = {owner, 0, ++statics.last_ticket};
                statics.live.emplace(buffer.ticket, owner);
            }
            release(handler_array);
        }
        require_released();
    }
    bool scratch(uint32_t id) const {
        return id >= first_region && id < output_id;
    }
    Word allocate(uint64_t size) {
        if (!size || size > 256 || region_count >= temporary.size()) fail(7, "interpolation scratch limit");
        const auto index = region_count++;
        temporary[index].resize(static_cast<size_t>(size));
        return {Role::Pointer, 0, first_region + index};
    }
    Word& record_field(uint32_t token) {
        if (token >= number_first && token <= number_last)
            return number_fields[token - number_first];
        if (token >= list_first && token <= list_last)
            return list_fields[token - list_first];
        fail(5, "unsupported interpolation value field");
    }
    static uint32_t record_id(uint32_t token) {
        if (token >= number_first && token <= number_last) return number_first;
        if (token >= list_first && token <= list_last) return list_first;
        return 0;
    }
    const std::vector<int32_t>& groups(const Word& array) const {
        require(array.role == Role::Groups && array.id);
        const auto kind = array.count == 0x04000aa8 ? StringOp::CurrencyGroups :
                          array.count == 0x04000aa9 ? StringOp::PercentGroups : StringOp::GroupSizes;
        return strings.number_group_values(kind, array.id);
    }
    std::vector<uint32_t>& array_data(Word array) {
        require(array.role == Role::Array && array.id < statics.arrays.size());
        return statics.arrays[array.id];
    }

    [[noreturn]] void fail(int32_t code, const char* message) const {
        throw ir::Error{code, method, offset, message, &graph.image_};
    }
    void require(bool ok) const {
        if (!ok) fail(3, "invalid interpolation numeric frame");
    }
    static Word number(uint32_t bits) { return {Role::I4, bits}; }
    static Word wide(uint64_t bits) { return {Role::I8, bits}; }
    static Word address(Word& slot) { return {Role::Slot, 0, 0, 0, 1, &slot}; }
    static Word table(uint32_t type) { return {Role::Table, uint64_t{type} << 2, type}; }
    static Word object(uint32_t type) { return {Role::Type, type, type}; }
    static Word text_value(uint32_t id) { return {Role::String, id, id}; }
    static Word provider_value(uint32_t handle) { return {Role::Provider, handle, handle}; }
    Word argument(uint64_t bits, Kind kind) const {
        if (kind == Kind::I64) return wide(bits);
        require(bits <= UINT32_MAX && (kind == Kind::String || kind == Kind::I32));
        const auto id = static_cast<uint32_t>(bits);
        return kind == Kind::String ? text_value(id) : number(id);
    }
    static Word scalar(uint64_t bits, bool large) {
        return large ? wide(bits) : number(static_cast<uint32_t>(bits));
    }
    Word value(Word v) const {
        if (v.role != Role::Slot) return v;
        require(v.slot != nullptr && v.slot->role != Role::Slot);
        return *v.slot;
    }
    Word& destination(const Word& v) const {
        require(v.role == Role::Slot && v.slot != nullptr);
        return *v.slot;
    }
    uint32_t u32(const Word& v) const {
        require(v.role == Role::I4 || v.role == Role::I8);
        return static_cast<uint32_t>(v.bits);
    }
    uint64_t extent(const Word& v) const {
        if (pooled(v.id)) return uint64_t{statics.characters.size(owner_of(v.id))} * 2;
        if (v.id == input_id) return input_text.size() * 2;
        if (v.id == output_id && allocating_method) return uint64_t{pending.length()} * 2;
        if (v.id == output_id) return shared ? appended.size() * 2 : uint64_t{limit} * 2;
        if (scratch(v.id)) return temporary[v.id - first_region].size();
        if (v.id == count_digits_data || v.id == log_data || v.id == ascii_digits_data ||
            v.id == wide_lengths || v.id == wide_thresholds)
            return graph.initializers_.at(v.id).size();
        return v.id ? strings.text(v.id).size() * 2 : 0;
    }
    Word pointer(Word v) const {
        require(v.role == Role::Span || v.role == Role::Pointer);
        v.role = Role::Pointer;
        v.count = 0;
        return v;
    }
    Word move(Word v, uint64_t n) const {
        require(v.role == Role::Pointer);
        v.bits += n; // CLI native offsets, including negative offsets, wrap modulo 2^64.
        // A reverse walk can retain the predecessor after its final store.
        // All loads, stores and span construction validate their full range.
        require(v.bits <= extent(v) || v.bits + v.scale == 0);
        return v;
    }
    const uint8_t* read(Word v, uint64_t n) const {
        require(v.role == Role::Pointer && v.bits <= extent(v) && n <= extent(v) - v.bits);
        if (pooled(v.id))
            return reinterpret_cast<const uint8_t*>(statics.characters.array(owner_of(v.id)).data()) + v.bits;
        if (scratch(v.id)) return temporary[v.id - first_region].data() + v.bits;
        if (v.id == input_id) return reinterpret_cast<const uint8_t*>(input_text.data()) + v.bits;
        if (v.id == output_id) {
            require(!allocating_method);
            if (initial_owner)
                return reinterpret_cast<const uint8_t*>(statics.characters.array(initial_owner).data() + initial_start)
                       + v.bits;
            if (shared) return reinterpret_cast<const uint8_t*>(appended.data()) + v.bits;
            const auto first = uint64_t{written} * 2;
            require(v.bits >= first && v.bits + n <= first + appended.size() * 2);
            return reinterpret_cast<const uint8_t*>(appended.data()) + (v.bits - first);
        }
        if (v.id == count_digits_data || v.id == log_data || v.id == ascii_digits_data ||
            v.id == wide_lengths || v.id == wide_thresholds)
            return graph.initializers_.at(v.id).data() + v.bits;
        require(v.id != 0);
        return reinterpret_cast<const uint8_t*>(strings.text(v.id).data()) + v.bits;
    }
    uint8_t* write(Word v, uint64_t n) {
        if (v.id == output_id && allocating_method) {
            require(v.role == Role::Pointer && !((v.bits | n) & 1) && v.bits <= extent(v) && n <= extent(v) - v.bits);
            return pending.suffix(static_cast<uint32_t>(v.bits / 2), static_cast<uint32_t>(n / 2));
        }
        const auto first = uint64_t{written} * 2;
        if (pooled(v.id) || scratch(v.id)) {
            require(v.role == Role::Pointer && v.bits <= extent(v) && n <= extent(v) - v.bits);
            if (pooled(v.id))
                return reinterpret_cast<uint8_t*>(statics.characters.mutable_data(owner_of(v.id))) + v.bits;
            return temporary[v.id - first_region].data() + v.bits;
        }
        const auto base = uint64_t{destination_start} * 2;
        const auto last = base + uint64_t{limit} * 2;
        require(v.role == Role::Pointer && v.id == output_id && v.bits >= base + first &&
                v.bits <= last && n <= last - v.bits && last <= extent(v));
        if (initial_owner)
            return reinterpret_cast<uint8_t*>(statics.characters.mutable_data(initial_owner) + initial_start) + v.bits;
        if (shared) return reinterpret_cast<uint8_t*>(appended.data()) + v.bits;
        const auto end = (v.bits - first + n + 1) / 2;
        if (end > appended.size()) appended.resize(static_cast<size_t>(end));
        return reinterpret_cast<uint8_t*>(appended.data()) + (v.bits - first);
    }
    void copy(Word to, Word from, uint64_t length) {
        if (!length) return;
        read(from, length); // Validate before growing a destination that may alias it.
        auto* target = write(to, length);
        const auto* source = read(from, length);
        std::memmove(target, source, static_cast<size_t>(length));
    }
    Word load(Word v, uint32_t n) const {
        uint64_t bits = 0;
        require(n <= sizeof(bits));
        std::memcpy(&bits, read(v, n), n);
        return scalar(bits, n == 8);
    }
    void store(Word to, Word data, uint32_t n) {
        require((data.role == Role::I4 || data.role == Role::I8) && n <= sizeof(data.bits));
        std::memcpy(write(to, n), &data.bits, n);
    }

    static uint32_t provider_type(uint32_t handle) {
        return handle & 0x10000u ? info_type : culture_type;
    }
    uint32_t type_argument(uint32_t token, uint32_t width) const {
        switch (token) {
        case 0x06001a98: case 0x06001a99: case 0x060082bc: case 0x060082bd:
            require(primitive.type != 0);
            return primitive.type;
        case 0x06001e74: return width == 2 ? char_type : int_type;
        case 0x06001ce8: case 0x06001e8a: return char_type;
        case 0x0600379b: case 0x060037a6: case 0x060037a9: case 0x060037cb:
        case 0x060037d0: case 0x060037d3: case 0x060037d6: case 0x060037d9:
        case 0x060037bb: case 0x060037c0: case 0x060037c3: return char_type;
        case 0x06001b08: return width == 1 ? byte_type : char_type;
        case 0x06008170: return enum_type;
        case 0x0600812f: return width == 8 ? ulong_type : long_type;
        case 0x06003e16: return bool_type;
        case 0x06003e21: return 0x02000321;
        case 0x06008369: return span_type;
        default: fail(5, "unsupported interpolation type argument");
        }
    }
    bool instance(Word v, uint32_t type) const {
        if (v.role == Role::Box) return primitive.try_format && (type == 0x02000165 || type == 0x02000179);
        if (v.role == Role::Provider) return v.id && type == provider_type(v.id);
        if (v.role == Role::Type) return type == runtime_type_token;
        return false;
    }

#include "vm/typed/linked_interpolation_pool.inc"

    Word field(Word owner, uint32_t token, bool byref) {
        const auto v = value(owner);
        switch (v.role) {
        case Role::Processor:
            if (token == 0x040000b5) return number(v.id);
            if (token == 0x040000b6) return number(v.count);
            break;
        case Role::PartitionSet: case Role::Partition:
        case Role::Pool: case Role::Registry: case Role::Container:
        case Role::EntryAddress: case Role::KeyAddress:
            return pool_field(v, token, byref);
        case Role::Events:
            if (token == 0x04002152) return number(0);
            break;
        case Role::BucketAddress:
            require(token == 0x04000bfb && !byref && v.id < statics.thread_buckets.size());
            return array_value(statics.thread_buckets[v.id]);
        case Role::Record: {
            require(v.id == record_id(token));
            auto& selected = record_field(token);
            return byref ? address(selected) : selected;
        }
        case Role::Handler:
            if (graph.writing_) {
                if (token == writer_span)
                    return {Role::Span, uint64_t{destination_start} * 2, output_id, limit, 2};
                if (token == writer_position) return number(position);
                if (token == writer_provider) return provider_value(provider);
                if (token == writer_success) return number(success);
                if (token == writer_custom) return number(0);
                break;
            }
            if (token == chars) return handler_span;
            if ((token == rented || (token == 0x04001164 &&
                 (method == 0x06004bff || method == 0x06004c15))) && !byref) return handler_array;
            if (token == position_field) return number(position);
            if (token == 0x040016a3) return provider_value(provider);
            // No user-defined provider can inhabit this closed receiver.
            if (token == 0x040016a7) return number(0);
            break;
        case Role::Span:
            if (token == span_ref || token == read_only_ref || token == 0x0a000788 ||
                token == 0x0a000789 || token == 0x0a0001f6)
                return pointer(v);
            if (token == span_len || token == read_only_len) return number(v.count);
            break;
        case Role::WidePair:
            if (token == 0x0a0000fd) return wide(v.bits);
            if (token == 0x0a0000fe) return wide((uint64_t{v.count} << 32) | v.id);
            break;
        case Role::Pair:
            if (token == 0x0a0000fb) return number(static_cast<uint32_t>(v.bits));
            if (token == 0x0a0000fc) return number(v.id);
            break;
        case Role::String:
            require(v.id != 0);
            if (token == 0x04000382) return number(v.id == output_id ? pending.length() :
                static_cast<uint32_t>(strings.text(v.id).size()));
            if (token == 0x04000383) return {Role::Pointer, 0, v.id, 0, 2};
            break;
        case Role::Provider:
            require(v.id != 0);
            if (provider_type(v.id) == culture_type) {
                if (token == 0x04000988) return provider_value(v.id | 0x10000u);
                if (token == 0x0400098c) return number(0);
            } else {
                const auto get = [&](StringOp op) { return strings.globalization(op, v.id, {}); };
                if (token >= 0x04000aa7 && token <= 0x04000aa9)
                    return {Role::Groups, v.id, v.id, token};
                if (token == 0x04000aaa) return text_value(get(StringOp::PositiveSign));
                if (token == 0x04000aae) return text_value(get(StringOp::CurrencyGroupSeparator));
                if (token == 0x04000aaf) return text_value(get(StringOp::CurrencyDecimalSeparator));
                if (token == 0x04000ab0) return text_value(get(StringOp::CurrencySymbol));
                if (token == 0x04000ab4) return text_value(get(StringOp::PercentDecimalSeparator));
                if (token == 0x04000ab5) return text_value(get(StringOp::PercentGroupSeparator));
                if (token == 0x04000ab6) return text_value(get(StringOp::PercentSymbol));
                if (token == 0x04000ab7) return text_value(get(StringOp::PerMilleSymbol));
                if (token == 0x04000ac8) return number(get(StringOp::CurrencyDecimalDigits));
                if (token == 0x04000ac9) return number(get(StringOp::CurrencyPositive));
                if (token == 0x04000aca) return number(get(StringOp::CurrencyNegative));
                if (token == 0x04000acc) return number(get(StringOp::PercentPositive));
                if (token == 0x04000acd) return number(get(StringOp::PercentNegative));
                if (token == 0x04000ace) return number(get(StringOp::PercentDecimalDigits));
                if (token == 0x04000aab) return text_value(get(StringOp::NegativeSign));
                if (token == 0x04000aac) return text_value(get(StringOp::DecimalSeparator));
                if (token == 0x04000aad) return text_value(get(StringOp::GroupSeparator));
                if (token == 0x04000ac7) return number(get(StringOp::NumberDecimalDigits));
                if (token == 0x04000acb) return number(get(StringOp::NumberNegative));
            }
            break;
        case Role::TypeHandle:
            if (token == 0x040002f7) return object(v.id);
            break;
        case Role::Type:
            if (token == 0x04000322) return table(v.id);
            break;
        case Role::Handle:
            if (token == 0x0400161e) return table(v.id);
            break;
        case Role::Table:
            if (token == 0x0400160a && (v.id == long_type || v.id == ulong_type || v.id == double_type ||
                                      v.id == int_type || v.id == char_type ||
                                      v.id == bool_type || v.id == byte_type ||
                                      (primitive.type && v.id == primitive.type)))
                return table(value_type);
            if (token == 0x0400160b) return {Role::Auxiliary, v.bits, v.id};
            // Only project the closed primitive and the exact helper types.
            if (token == 0x04001607 && (v.id == long_type || v.id == ulong_type || v.id == double_type ||
                                      v.id == int_type || v.id == char_type ||
                                      v.id == bool_type || v.id == byte_type ||
                                      (primitive.type && v.id == primitive.type))) return number(0x60000u);
            if (token == 0x04001607 && v.id == span_type) return number(0x40000u);
            if (token == 0x04001607 && v.id == 0x02000321) return number(0);
            break;
        case Role::Auxiliary:
            if (token == 0x0400161d) return {Role::ExposedType, v.bits, v.id};
            break;
        case Role::FieldHandle:
            if (token == 0x0400030e) return {Role::FieldInfo, v.bits, v.id};
            break;
        case Role::FieldInfo:
            if (token == 0x0400030d) return {Role::Field, v.bits, v.id};
            break;
        default: break;
        }
        fail(5, "unsupported interpolation number field");
    }

    void set_field(Word owner, uint32_t token, Word v) {
        if (owner.role == Role::PartitionSet || owner.role == Role::Partition ||
            owner.role == Role::Pool || owner.role == Role::Registry || owner.role == Role::Container ||
            owner.role == Role::EntryAddress || owner.role == Role::KeyAddress || owner.role == Role::Callback) {
            require(!v.slot && v.role != Role::Empty);
            destination(pool_field(owner, token, true)) = v;
            return;
        }
        if (owner.role == Role::Handler) {
            if (method == 0x06004bff) {
                require(token >= 0x04001164 && token <= 0x04001166);
                token = token == 0x04001164 ? rented : token == 0x04001165 ? chars : position_field;
            }
            if (graph.writing_) {
                // Only the destination and provider supplied to this constructor
                // may be captured. No byref into this interpreter can escape.
                if (token == writer_span) {
                    require(v.role == Role::Span && v.id == output_id && !v.bits && v.count == limit && v.scale == 2);
                    return;
                }
                if (token == writer_provider) {
                    require((v.role == Role::Provider || v.role == Role::Null) && v.id == provider);
                    return;
                }
                if (token == writer_success) {
                    success = u32(v) != 0;
                    return;
                }
                if (token == writer_custom) {
                    if (u32(v)) fail(5, "unsupported interpolation custom provider");
                    return;
                }
            }
            if (!graph.writing_ && token == 0x040016a3) {
                require((v.role == Role::Null || v.role == Role::Provider) && v.id == provider);
                return;
            }
            if (!graph.writing_ && token == 0x040016a7) {
                if (u32(v)) fail(5, "unsupported interpolation custom provider");
                return;
            }
            if (method == 0x060082b5 && token == rented) {
                require(v.role == Role::Null);
                handler_array = v;
                return;
            }
            if (method == 0x060082b5 && token == chars) {
                require(v.role == Role::Span && v.id == output_id && !v.bits && v.count == limit && v.scale == 2);
                handler_span = v;
                return;
            }
            if (!graph.writing_ && token == rented) {
                require(v.role == Role::CharArray && owner_of(v.id) == v.bits);
                handler_array = v;
                return;
            }
            if (!graph.writing_ && token == chars) {
                require(v.role == Role::Span && v.id == handler_array.id && v.count == handler_array.count &&
                        !v.bits && v.scale == 2);
                handler_span = v;
                return;
            }
            require(token == (graph.writing_ ? writer_position : position_field));
            const auto pos = u32(v);
            require(pos >= written && pos <= (graph.writing_ ? limit : handler_span.count));
            position = pos;
            return;
        }
        if (owner.role == Role::BucketAddress) {
            require(token == 0x04000bfb && v.role == Role::Null &&
                    owner.id < statics.thread_buckets.size() && statics.thread_buckets[owner.id]);
            statics.thread_buckets[owner.id] = 0;
            return;
        }
        auto& target = destination(owner);
        if (token == 0x040011a8 || token == 0x0a001afe) {
            require(v.role == Role::I8 && v.bits && target.role == Role::Empty);
            target = {token == 0x040011a8 ? Role::DependentHandle : Role::WeakHandle, v.bits};
            return;
        }
        if (token == 0x04000bfb) {
            require(target.role == Role::Empty && v.role == Role::CharArray);
            target = {Role::BucketValue, v.bits, v.id};
            return;
        }
        if (token == 0x04000bfc) {
            require(target.role == Role::BucketValue && u32(v) == 0);
            return;
        }
        if (const auto id = record_id(token)) {
            if (target.role == Role::Empty) target = {Role::Record, id, id};
            require(target.role == Role::Record && target.id == id && v.role != Role::Slot);
            record_field(token) = v;
        } else if (token == span_ref || token == read_only_ref) {
            require(v.role == Role::Pointer);
            v.role = Role::Span;
            target = v;
        } else if (token == span_len || token == read_only_len) {
            const auto count = u32(v);
            require(target.role == Role::Span && target.scale && target.bits <= extent(target) &&
                    count <= (extent(target) - target.bits) / target.scale);
            target.count = count;
        } else if (token == 0x04001700) {
            require(method == 0x060083b5 && v.role == Role::SlotPointer && v.slot);
            target = v;
            target.role = Role::StackHandle;
        } else if (token == 0x0400161e) {
            require(v.role == Role::Table);
            target = {Role::Handle, v.bits, v.id};
        } else if (token == 0x040002f7) {
            require(v.role == Role::Type);
            target = {Role::TypeHandle, v.bits, v.id};
        } else if (token == 0x0a000e8a) {
            require(v.role == Role::I4 || v.role == Role::I8);
            target = {v.role == Role::I8 ? Role::WidePair : Role::Pair, v.bits};
        } else if (token == 0x0a000e8b) {
            require((target.role == Role::Pair && v.role == Role::I4) ||
                    (target.role == Role::WidePair && v.role == Role::I8));
            target.id = u32(v);
            target.count = static_cast<uint32_t>(v.bits >> 32);
        } else fail(5, "unsupported interpolation number field store");
    }

    uint32_t block_size(uint32_t member) const {
        switch (member) {
        case 0x2b0001b9: return 1;
        case 0x2b00022a: case 0x2b000220: return 2;
        case 0x2b00022b: case 0x2b000221: return 4;
        case 0x2b00022c: case 0x2b000222: return 8;
        case 0x2b0004e7: case 0x2b0004e8: return 16;
        case 0x2b0004ea: case 0x2b0004eb: return 64;
        default: fail(5, "unsupported interpolation copy width");
        }
    }

    Word intrinsic(uint32_t target, uint32_t member, Arguments& args) {
        auto a = args[0];
        const auto b = args[1];
        const auto c = args[2];
        switch (target) {
        case 0x06001321: case 0x06003e0e: case 0x06003e2f: case 0x06003e38:
        case 0x06004d1b: case 0x06007aa3: case 0x06008106: case 0x06008107: case 0x06008178:
        case 0x0600008f: case 0x060000bd: case 0x060000be: case 0x060000ce:
        case 0x06000144: case 0x0600014a: case 0x06000553: case 0x06003e00: case 0x06007ad2:
            return pool_service(target, args);
        case 0x06000965: {
            // String.FastAllocateString(MethodTable*, nint) is an InternalCall.
            // The outer overload and TypeHandleOf<String> both run as IL.
            require(method == 0x06000966 && a.role == Role::Table &&
                    a.id == graph.methods_.at(method).owner && !allocating_method && b.bits <= UINT32_MAX);
            pending.allocate(strings, u32(b));
            return text_value(output_id);
        }
        case string_ctor: {
            // Materialize only the current checked span. A number builder
            // may have moved from localloc into an active pool lease.
            require((method == 0x06001e8a || method == 0x06001ce8) && b.role == Role::Span &&
                    b.scale == 2 && (scratch(b.id) || (method == 0x06001ce8 && pooled(b.id))));
            if (!b.count) return text_value(strings.create({}));
            const auto bytes = uint64_t{b.count} * 2;
            const auto source = read(pointer(b), bytes);
            LinkedStringConstruction copy;
            copy.allocate(strings, b.count);
            std::memcpy(copy.region(0, b.count), source, static_cast<size_t>(bytes));
            return text_value(copy.publish(strings));
        }
        case 0x060005cb: {
            // GC.AllocateNewArray writes its sole result via the live
            // ObjectHandleOnStack of AllocateNewArrayWorker<Char>.
            const auto handle = args[3];
            require(method == 0x06000615 && a.role == Role::Table && a.id == 0x1b000035 &&
                    u32(c) == 0x10 && handle.role == Role::StackHandle && handle.slot &&
                    handle.slot->role == Role::Null);
            *handle.slot = new_char_array(u32(b));
            return {};
        }
        case 0x0600035f:
            copy(a, b, c.bits);
            return {};
        case 0x060007f3: {
            require(a.role == Role::Field && (a.id == count_digits_data || a.id == wide_thresholds));
            const auto& data = graph.initializers_.at(a.id);
            destination(b) = {Role::Pointer, 0, a.id};
            destination(c) = number(static_cast<uint32_t>(data.size()));
            return number(1);
        }
        case 0x06008361:
            require(a.role == Role::Null || a.role == Role::CharArray);
            return a;
        case 0x06007ba9:
            if (a.role == Role::Spill && member == 0x2b00088e)
                return {Role::SpillAddress, 0, a.id, a.count};
            if (a.role == Role::CharArray) {
                require(owner_of(a.id) == a.bits);
                return {Role::Pointer, 0, a.id, 0, 2};
            }
            require(a.role == Role::IntArray && scratch(a.id));
            return {Role::Pointer, 0, a.id, 0, 4};
        case 0x0600811b:
            require(a.role == Role::Provider && a.id);
            return table(provider_type(a.id));
        case 0x06008158:
            require(a.role == Role::Table && (a.id == long_type || a.id == ulong_type));
            return number(8);
        case 0x06002e19: case 0x06006c15: case 0x06006c1e:
        case 0x06007833: case 0x06007835: case 0x06008134:
            return number(0);
        case 0x0600835f:
            if (method == 0x06008383 && a.role == Role::Slot && a.slot) return {Role::SlotPointer, 1};
            if (method == 0x060083b6 && member == 0x2b00117d) {
                require(a.role == Role::Slot && (value(a).role == Role::Null || value(a).role == Role::Buckets));
                a.role = Role::SlotPointer;
                return a;
            }
            require(a.role == Role::Pointer || a.role == Role::ExposedType);
            return a;
        case 0x06008362:
            if (a.role == Role::Slot) {
                if (member == 0x2b000a6e || member == 0x2b000204) {
                    require(value(a).role == Role::Null || value(a).role == Role::PartitionSet);
                    return a;
                }
                require((method == 0x06008369 && (value(a).role == Role::Span || value(a).role == Role::R8)) ||
                        ((method == 0x06008369 || method == 0x06003e16) && value(a).role == Role::I4));
                return a;
            }
            if (member == 0x2b000aa9 && a.role == Role::KeyAddress) return a;
            a = pointer(a);
            a.scale = member == 0x2b000088 ? 8u : member == 0x2b0004b9 ? 2u : 1u;
            return a;
        case 0x06008363: case 0x06008364: case 0x06008366: case 0x06008367: {
            if (a.role == Role::SpillAddress && member == 0x2b00088f) {
                const auto index = u32(b);
                require(index < a.count);
                return address(pool().references.at(a.id).at(index));
            }
            const auto distance = b.role == Role::I4
                ? static_cast<uint64_t>(static_cast<int32_t>(b.bits)) : b.bits;
            return move(a, distance * (target == 0x06008367 ? 1u : a.scale));
        }
        case 0x06008368: case 0x06008381:
            require(a.role == Role::Pointer && b.role == Role::Pointer);
            if (target == 0x06008368) return number(a.id == b.id && a.bits == b.bits);
            // Non-overlapping arenas occupy separate virtual 4-GiB ranges.
            return wide((uint64_t{b.id - a.id} << 32) + b.bits - a.bits);
        case 0x0600836f:
            copy(a, b, u32(c));
            return {};
        case 0x06008379: {
            if (member == 0x2b00121a) {
                if (method == 0x06008369 && value(a).role == Role::R8) return wide(value(a).bits);
                require(method == 0x06008369 && (value(a).role == Role::Span || value(a).role == Role::I4));
                return value(a);
            }
            const auto n = block_size(member);
            std::memcpy(block.data(), read(a, n), n);
            return {Role::Block, ++generation, 0, n};
        }
        case 0x0600837b: {
            const auto n = block_size(member);
            require(b.role == Role::Block && b.count == n && b.bits == generation);
            std::memcpy(write(a, n), block.data(), n);
            return {};
        }
        default: fail(5, "unsupported interpolation boundary");
        }
    }

    double real_value(Word v) const {
        require(v.role == Role::R8);
        double result;
        std::memcpy(&result, &v.bits, sizeof(result));
        return result;
    }
    static Word floating(double value) {
        Word result{Role::R8};
        std::memcpy(&result.bits, &value, sizeof(value));
        return result;
    }
    Word binary(uint32_t op, Word a, Word b) const {
        if (a.role == Role::R8 || b.role == Role::R8) {
            require(op == 0x5a || op == 0x5b);
            const auto x = real_value(a), y = real_value(b);
            return floating(op == 0x5a ? x * y : x / y);
        }
        if (op == 0x59 && a.role == Role::Pointer && b.role == Role::Pointer) {
            require(a.id == b.id);
            return wide(a.bits - b.bits);
        }
        if ((op == 0x58 || op == 0x59) && a.role == Role::Pointer)
            return move(a, op == 0x58 ? b.bits : uint64_t{} - b.bits);
        const bool large = a.role == Role::I8 || b.role == Role::I8 || a.role == Role::Pointer ||
                           a.role == Role::Table;
        const auto x = a.bits;
        const auto y = b.bits;
        switch (op) {
        case 0x58: return scalar(x + y, large);
        case 0x59: return scalar(x - y, large);
        case 0x5a: return scalar(x * y, large);
        case 0x5b: {
            const int64_t left = large ? static_cast<int64_t>(x) : static_cast<int32_t>(x);
            const int64_t right = large ? static_cast<int64_t>(y) : static_cast<int32_t>(y);
            require(right && !(left == (large ? INT64_MIN : INT32_MIN) && right == -1));
            return scalar(static_cast<uint64_t>(left / right), large);
        }
        case 0x5c: require(y != 0); return scalar(x / y, large);
        case 0x5e: require(y != 0); return scalar(x % y, large);
        case 0x5f: return scalar(x & y, large);
        case 0x60: return scalar(x | y, large);
        case 0x61: return scalar(x ^ y, large);
        case 0x62:
            require(a.role == Role::I4 || a.role == Role::I8);
            return a.role == Role::I4 ? number(static_cast<uint32_t>(x) << (y & 31u)) : wide(x << (y & 63u));
        case 0x63: {
            const auto n = y & (large ? 63u : 31u);
            if (large) return wide(static_cast<uint64_t>(static_cast<int64_t>(x) >> n));
            return number(static_cast<uint32_t>(static_cast<int32_t>(x) >> n));
        }
        case 0x64: return scalar(x >> (y & (large ? 63u : 31u)), large);
        case 0xd9:
            require(!y || x <= UINT64_MAX / y);
            return scalar(x * y, large);
        case 0xd8:
            require(!large && x <= INT32_MAX && (y == 0 || x <= INT32_MAX / y));
            return number(static_cast<uint32_t>(x * y));
        default: fail(5, "unsupported interpolation arithmetic");
        }
    }

    bool compare(uint32_t op, Word a, Word b) const {
        if (a.role == Role::R8 || b.role == Role::R8) {
            require(op == 0x2e || op == 0xfe01 || op == 0x32 || op == 0xfe04);
            const auto x = real_value(a), y = real_value(b);
            return op == 0x2e || op == 0xfe01 ? x == y : x < y;
        }
        const auto x = a.bits;
        const auto y = b.bits;
        const int64_t sx = a.role == Role::I4 ? static_cast<int32_t>(x) : static_cast<int64_t>(x);
        const int64_t sy = b.role == Role::I4 ? static_cast<int32_t>(y) : static_cast<int64_t>(y);
        switch (op) {
        case 0x2e: case 0xfe01: return x == y;
        case 0x2f: return sx >= sy;
        case 0x30: case 0xfe02: return sx > sy;
        case 0x31: return sx <= sy;
        case 0x32: case 0xfe04: return sx < sy;
        case 0x33: return x != y;
        case 0x34: return x >= y;
        case 0x35: case 0xfe03: return x > y;
        case 0x36: return x <= y;
        case 0x37: case 0xfe05: return x < y;
        default: return false;
        }
    }


    Word static_patterns(const Method& caller, const Instruction& ins, uint32_t depth) {
        if (!statics.initialized) {
            const auto& ctor = definition(graph.image_, number_initializer);
            if (depth <= 1) fail(7, "interpolation static initialization depth");
            Arguments args{};
            if (observer) observer(graph.image_, caller, ins, ctor, "enter");
            const auto result = run(ctor, args, depth - 1, 2);
            method = caller.token;
            offset = ins.il;
            require(result.role == Role::Empty && array_count == statics.arrays.size());
            if (observer) observer(graph.image_, caller, ins, ctor, "return");
            statics.initialized = true;
        }
        return {Role::Array, 1, ins.operand - first_pattern_array};
    }

    Word run(const Method& target, Arguments& args, uint32_t depth, uint32_t width, uint32_t incoming = 0) {
        if (!depth) fail(7, "interpolation numeric depth limit");
        const auto& body = graph.methods_.at(target.token);
        // Only the pinned ConditionalWeakTable.Add has a protected region.
        // On a normal leave execute its original finally. On an aborted
        // execution no more IL is charged and the private gate is detached.
        struct GateScope {
            PoolState* state;
            ~GateScope() { if (state) state->detach_monitor(); }
        } gate{target.token == 0x06008231 || target.token == 0x06003a23 || target.token == 0x06003a24
                   ? &pool() : nullptr};
        require(!gate.state || !gate.state->entered());
        uint32_t continuation = UINT32_MAX;
        std::vector<Word> locals(target.local_count);
        std::array<Word, 16> stack{};
        size_t top = 0;
        size_t pc = 0;
        const auto push = [&](Word v) {
            require(top < target.max_stack && top < stack.size() && v.role != Role::Empty);
            stack[top++] = v;
        };
        const auto pop = [&]() {
            require(top != 0);
            return stack[--top];
        };
        while (pc < body.code.size()) {
            const auto& ins = body.code[pc++];
            method = target.token;
            offset = ins.il;
            if (!fuel) fail(7, "interpolation numeric instruction budget");
            --fuel;
            const auto op = ins.op;
            const auto operand = ins.operand;
            if (op >= 0x2b && op <= 0x44) {
                const auto kind = op >= 0x38 ? op - 0x0du : op;
                bool branch = true;
                if (kind == 0x2c || kind == 0x2d) {
                    const auto v = pop();
                    branch = (v.bits != 0 || v.role == Role::Box || v.role == Role::IntArray) == (kind == 0x2d);
                } else if (kind != 0x2b) {
                    const auto b = pop();
                    branch = compare(kind, pop(), b);
                }
                if (branch) pc = ins.target;
                continue;
            }
            switch (op) {
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e:
                require(operand < args.size()); push(args[operand]); break;
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x11:
                require(operand < locals.size()); push(locals[operand]); break;
            case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13:
                require(operand < locals.size()); locals[operand] = pop(); break;
            case 0x0f: require(operand < args.size()); push(address(args[operand])); break;
            case 0x10: require(operand < args.size()); args[operand] = pop(); break;
            case 0x12: require(operand < locals.size()); push(address(locals[operand])); break;
            case 0x14: push({Role::Null}); break;
            case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b:
            case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20: push(number(operand)); break;
            case 0x23: push({Role::R8, ins.wide}); break;
            case 0x25: require(top != 0); push(stack[top - 1]); break;
            case 0x26: pop(); break;
            case 0x2a:
                require(top <= 1 && (!gate.state || !gate.state->entered()));
                if (!top) return {};
                require(stack[0].role != Role::Slot);
                if (stack[0].role == Role::String && stack[0].id == output_id && method != 0x06000966) {
                    require(method == allocating_method);
                    allocating_method = 0;
                    return text_value(pending.publish(strings));
                }
                return stack[0];
            case 0x45: {
                const auto i = u32(pop());
                if (i < ins.targets.size()) pc = ins.targets[i];
                break;
            }
            case 0x46: case 0x47: case 0x48: case 0x49: case 0x4a: case 0x4b: {
                const auto size = op < 0x48 ? 1u : op < 0x4a ? 2u : 4u;
                auto v = value(pop());
                if (v.role == Role::Pointer) v = load(v, size);
                if (v.role == Role::Box) {
                    require(method == primitive.try_format);
                    v = number(static_cast<uint32_t>(v.bits));
                }
                require(v.role == Role::I4);
                auto bits = u32(v);
                if (size < 4) {
                    const auto sign = (op & 1) ? 0u : 1u << (8 * size - 1);
                    bits = ((bits & ((1u << (8 * size)) - 1)) ^ sign) - sign;
                }
                push(number(bits));
                break;
            }
            case 0x4c: {
                const auto source = pop();
                const auto v = value(source);
                if (v.role == Role::Box || (source.role == Role::Slot && v.role == Role::I8 &&
                                            method == graph.entry_.token)) {
                    require((method == primitive.try_format ||
                             (source.role == Role::Slot && method == graph.entry_.token &&
                              graph.entry_.name == "ToString")) &&
                            (primitive.type == long_type || primitive.type == ulong_type));
                    push(wide(v.bits));
                } else push(load(v, 8));
                break;
            }
            case 0x50: {
                const auto v = pop();
                require(v.role == Role::ExposedType);
                push(object(v.id));
                break;
            }
            case 0x51: {
                const auto item = pop();
                require(item.role == Role::Null ||
                        (method == 0x06003a23 && item.role == Role::CharArray && !item.id && !item.slot));
                destination(pop()) = item;
                break;
            }
            case 0x52: case 0x81: {
                const auto data = pop();
                const auto dest = pop();
                if (op == 0x81 && operand == 0x02000320) {
                    require(dest.role == Role::BucketAddress && dest.id < statics.thread_buckets.size() &&
                            data.role == Role::BucketValue && owner_of(data.id) == data.bits);
                    statics.thread_buckets[dest.id] = static_cast<uint32_t>(data.bits);
                    break;
                }
                require(op == 0x52 || operand == generic_parameter || operand == generic_type_parameter);
                if (op == 0x52 && dest.role == Role::Slot) destination(dest) = number(u32(data) & 0xffu);
                else store(dest, data, op == 0x52 ? 1u : width);
                break;
            }
            case 0x53: {
                const auto data = pop();
                store(pop(), data, 2);
                break;
            }
            case 0x54: {
                const auto data = pop();
                const auto dest = pop();
                if (dest.role == Role::Pointer) store(dest, data, 4);
                else destination(dest) = number(u32(data));
                break;
            }
            case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5c: case 0x5e: case 0x5f:
            case 0x60: case 0x61: case 0x62: case 0x63: case 0x64: case 0xd8: case 0xd9: {
                const auto b = pop();
                push(binary(op, pop(), b));
                break;
            }
            case 0x65: {
                const auto v = pop();
                require(v.role == Role::I4 || v.role == Role::I8);
                push(scalar(uint64_t{} - v.bits, v.role == Role::I8));
                break;
            }
            case 0x66: push(number(~u32(pop()))); break;
            case 0x69: case 0x6d: {
                const auto v = pop();
                if (v.role != Role::R8) push(number(u32(v)));
                else {
                    require(op == 0x69);
                    const auto x = real_value(v);
                    const auto n = x != x ? 0 : x <= INT32_MIN ? INT32_MIN :
                                   x >= INT32_MAX ? INT32_MAX : static_cast<int32_t>(x);
                    push(number(static_cast<uint32_t>(n)));
                }
                break;
            }
            case 0x6c: {
                const auto v = pop();
                require(v.role == Role::I4 || v.role == Role::I8);
                push(floating(v.role == Role::I4 ? static_cast<double>(static_cast<int32_t>(v.bits)) :
                                                 static_cast<double>(static_cast<int64_t>(v.bits))));
                break;
            }
            case 0x6a: case 0xd3: {
                const auto v = pop();
                push(v.role == Role::I8 ? v : wide(static_cast<uint64_t>(static_cast<int32_t>(u32(v)))));
                break;
            }
            case 0x6e: case 0xe0: {
                const auto v = pop();
                push(v.role == Role::I4 ? wide(v.bits) : v);
                break;
            }
            case 0x71:
                require(operand == generic_parameter || operand == generic_type_parameter);
                if (method == 0x06003e21) {
                    const auto item = value(pop());
                    require(item.role == Role::Null || item.role == Role::PartitionSet);
                    push(item);
                } else push(load(pop(), width));
                break;
            case 0x72: push(text_value(strings.symbol(graph.literals_.at(operand)))); break;
            case 0x74: case 0x75: {
                const auto v = pop();
                if (instance(v, operand)) push(v);
                else if (op == 0x75) push({Role::Null});
                else fail(3, "invalid interpolation cast");
                break;
            }
            case 0x7b: case 0x7c: push(field(pop(), operand, op == 0x7c)); break;
            case 0x7d: {
                const auto v = pop();
                set_field(pop(), operand, v);
                break;
            }
            case 0x7e: {
                // The invariant-only execution context has a current culture
                // and no user-selected thread or process culture overrides.
                if (operand == 0x04000996) push(provider_value(1));
                else if (operand == 0x040003d8) push(number(1));
                else if (operand == 0x04000381) push(text_value(strings.symbol(u"")));
                else if (operand == 0x04000c01 || operand == 0x04000c02 || operand == 0x04000264 ||
                         operand == 0x04000d93 || operand == 0x04000d94 || operand == 0x04000d95 ||
                         operand == 0x040020a4 || operand == 0x0a0010cb || operand == 0x0a0010e1 ||
                         operand == 0x0a0010eb || operand == 0x0a0010ec) push(pool_root(target, ins, depth));
                else if (operand == 0x04000bdb) push({Role::Events, 1});
                else if (operand >= first_pattern_array && operand <= negative_patterns)
                    push(static_patterns(target, ins, depth));
                else fail(5, "unsupported interpolation static field");
                break;
            }
            case 0x7f:
                require(operand == log_data || operand == ascii_digits_data || operand == wide_lengths);
                push({Role::Pointer, 0, operand});
                break;
            case 0x8c: {
                const auto item = pop();
                if (operand == generic_type_parameter || operand == 0x1b000005) {
                    require(item.role == Role::Buckets || item.role == Role::Pool || item.role == Role::Null);
                    push(item);
                    break;
                }
                require(operand == generic_parameter);
                // The reference-type instantiation keeps the original String,
                // including null. Only closed value types need boxing.
                if (method == 0x06003e21) {
                    require(item.role == Role::Null || item.role == Role::PartitionSet);
                    push(item);
                } else if (item.role == Role::String) push(item);
                else {
                    require(item.role == (primitive.type == long_type || primitive.type == ulong_type
                                           ? Role::I8 : Role::I4));
                    push({Role::Box, item.bits});
                }
                break;
            }

            case 0x80: {
                const auto array = pop();
                if (operand == 0x04000264 || operand == 0x04000c01 || operand == 0x04000c02 ||
                    (operand >= 0x04000d93 && operand <= 0x04000d95) ||
                    (operand >= 0x040020a4 && operand <= 0x040020a6)) {
                    require(array.role == Role::I4 || array.role == Role::I8 || array.role == Role::R8);
                    pool().roots[operand] = array;
                    break;
                }
                if (operand == 0x0a0010cb || operand == 0x0a0010e1 ||
                    operand == 0x0a0010eb || operand == 0x0a0010ec) {
                    require(!array.slot && pool().roots.emplace(operand, array).second);
                    break;
                }
                require(method == number_initializer && array.role == Role::Array &&
                        operand == first_pattern_array + array.id);
                break;
            }
            case 0x8d: {
                const auto length = u32(pop());
                if (operand == 0x02000320 || operand == 0x02000321) {
                    require(length && length <= 27);
                    if (operand == 0x02000320) {
                        require(statics.thread_buckets.empty());
                        statics.thread_buckets.resize(length);
                        push({Role::Buckets, 1, 0, length});
                    } else push(pool_references(Role::Partitions, length));
                    break;
                }
                if (operand == 0x02000322 || operand == 0x02000074) {
                    push(pool_references(operand == 0x02000322 ? Role::Rows : Role::Spill, length));
                    break;
                }
                if (method == 0x0600824b && (operand == int_type || operand == 0x1b000749)) {
                    require(length && length <= 8);
                    if (operand == int_type) pool().keys.assign(length, number(0));
                    push({operand == int_type ? Role::Keys : Role::Entries, 1, 0, length});
                    break;
                }
                if (operand == generic_parameter && method == 0x06000606) {
                    require(width == 2);
                    push(new_char_array(length));
                    break;
                }
                if (operand == int_type) {
                    auto array = allocate(uint64_t{length} * 4);
                    array.role = Role::IntArray;
                    array.count = length;
                    array.scale = 4;
                    push(array);
                    break;
                }
                require(method == number_initializer && operand == 0x020000c9 &&
                        array_count < statics.arrays.size() && length <= 300);
                const auto id = array_count++;
                statics.arrays[id].assign(length, 0);
                push({Role::Array, 1, id});
                break;
            }
            case 0x8e: {
                const auto array = pop();
                if (array.role == Role::Buckets || array.role == Role::Partitions ||
                    array.role == Role::Rows || array.role == Role::Spill ||
                    array.role == Role::Keys || array.role == Role::Entries ||
                    array.role == Role::IntArray || array.role == Role::CharArray)
                    push(wide(array.count));
                else push(wide(groups(array).size()));
                break;
            }
            case 0x8f: {
                const auto i = u32(pop());
                const auto array = pop();
                require(i < array.count);
                if (array.role == Role::Keys && operand == int_type) push({Role::KeyAddress, 1, i});
                else if (array.role == Role::Entries && operand == 0x1b000749) push({Role::EntryAddress, 1, i});
                else if (array.role == Role::Partitions && operand == 0x02000321)
                    push(address(pool().references.at(array.id).at(i)));
                else {
                    require(operand == 0x02000320 && array.role == Role::Buckets);
                    push({Role::BucketAddress, 1, i});
                }
                break;
            }
            case 0x94: {
                const auto i = u32(pop());
                const auto source = pop();
                if (source.role == Role::Keys) {
                    require(i < pool().keys.size());
                    push(pool().keys[i]);
                    break;
                }
                const auto& sizes = groups(source);
                require(i < sizes.size());
                push(number(static_cast<uint32_t>(sizes[i])));
                break;
            }
            case 0x9a: {
                const auto i = u32(pop());
                const auto source = pop();
                if (source.role == Role::Partitions || source.role == Role::Rows || source.role == Role::Spill) {
                    require(i < source.count);
                    push(pool().references.at(source.id).at(i));
                    break;
                }
                const auto& array = array_data(source);
                require(i < array.size() && (array[i] != 0 || (source.id == 0 && method == 0x06001b0e)));
                push(text_value(array[i]));
                break;
            }
            case 0x9e: {
                const auto item = pop();
                const auto i = u32(pop());
                require(pop().role == Role::Keys && i < pool().keys.size() && item.role == Role::I4);
                pool().keys[i] = item;
                break;
            }
            case 0xa2: {
                const auto data = pop();
                const auto i = u32(pop());
                const auto dest = pop();
                if (dest.role == Role::Rows || dest.role == Role::Spill) {
                    require(i < dest.count && !data.slot &&
                            data.role == (dest.role == Role::Rows ? Role::Partition : Role::Null));
                    pool().references.at(dest.id).at(i) = data;
                    break;
                }
                auto& array = array_data(dest);
                require((method == number_initializer || (method == 0x06001b7f && dest.id == 0)) &&
                        data.role == Role::String && data.id && data.id != output_id && i < array.size());
                array[i] = data.id;
                break;
            }
            case 0xd0: {
                if (operand == count_digits_data || operand == wide_thresholds) {
                    push({Role::FieldHandle, operand, operand});
                    break;
                }
                if (method == 0x06008369 && width == 8) {
                    require(operand == generic_parameter || operand == 0x1b000032);
                    const auto item = operand == generic_parameter ? double_type : long_type;
                    push({Role::TypeHandle, item, item});
                    break;
                }
                if (method == 0x06008369 && width == 1) {
                    require(operand == generic_parameter || operand == 0x1b000032);
                    const auto item = (operand == generic_parameter) == bitcast_byte_source ? byte_type : bool_type;
                    push({Role::TypeHandle, item, item});
                    break;
                }
                const auto type = method == 0x06008170 && incoming == 0x2b0001be && operand == generic_parameter
                    ? graph.methods_.at(0x06000966).owner
                    : operand == generic_parameter || operand == generic_type_parameter || operand == 0x1b000032
                        ? type_argument(method, width) : operand;
                require(type >> 24 == 2 || (method == 0x06000615 && type == 0x1b000035 && width == 2));
                push({Role::TypeHandle, type, type});
                break;
            }
            case 0xd1: push(number(u32(pop()) & 0xffffu)); break;
            case 0xd2: push(number(u32(pop()) & 0xffu)); break;
            case 0xfe01: case 0xfe02: case 0xfe03: case 0xfe04: case 0xfe05: {
                const auto b = pop();
                push(number(compare(op, pop(), b)));
                break;
            }
            case 0xdc:
                require(continuation < body.code.size() && gate.state && !gate.state->entered() && !top);
                pc = continuation;
                continuation = UINT32_MAX;
                break;
            case 0xdd: case 0xde: {
                require(gate.state && body.handlers.size() == 1 && continuation == UINT32_MAX && !top);
                const auto& clause = body.handlers[0];
                require(pc - 1 >= clause.begin && pc - 1 < clause.end && ins.target >= clause.handler_end);
                continuation = ins.target;
                pc = clause.handler;
                break;
            }
            case 0xfe06:
                require(operand == 0x0a0010ed && method == 0x06003a19);
                push({Role::MethodPointer, operand, operand});
                break;
            case 0xfe0f: push(allocate(pop().bits)); break;
            case 0xfe15:
                if (method == 0x06004c15 && operand == body.owner) {
                    require(pop().role == Role::Handler);
                    handler_array = {Role::Null};
                    handler_span = {};
                    position = 0;
                } else if (operand == 0x1b00000b || operand == 0x1b00007e) destination(pop()) = {Role::Span, 0, 0, 0, 2};
                else if (operand == 0x1b000096) destination(pop()) = {Role::Pointer};
                else if (operand == 0x0200002e) destination(pop()) = {Role::Processor};
                else fail(5, "unsupported interpolation initobj");
                break;
            case 0xfe1c:
                if (method == 0x06008369 && (operand == generic_parameter || operand == 0x1b000032))
                    push(number(width == 1 ? 1u : width == 8 ? 8u : 16u));
                else if (operand == generic_parameter) push(number(width));
                else fail(5, "unsupported interpolation sizeof");
                break;

            case 0x28: case 0x6f: case 0x73: {
                const bool span_string = method == 0x0600058b && operand == 0x060006ef;
                const bool read_only_string = ins.constraint == 0x1b00000b && operand == 0x060006ef;
                const auto id = span_string ? 0x06001e8au : read_only_string ? 0x06001ce8u :
                    operand == 0x0a0007bf && width == 1 ? 0x06000e08u :
                    operand == 0x0a0007c0 && width == 1 ? 0x06000e09u : numeric_target(operand, primitive);
                if (!id) fail(5, "unsupported interpolation number dependency");
                const auto& next = definition(graph.image_, id);
                const auto count = next.parameter_count + ((next.flags & 0x10u) ? 0u : 1u);
                const bool construct = op == 0x73;
                Arguments child{};
                require(count <= child.size() && (!construct || count));
                for (size_t i = count; i > (construct ? 1u : 0u); --i) child[i - 1] = pop();
                Word instance_value;
                if (construct) {
                    instance_value = pool_instance(id);
                    child[0] = instance_value.role == Role::Empty ? address(instance_value) : instance_value;
                }
                if (span_string || read_only_string) {
                    require((read_only_string || ins.constraint == 0x1b000006) && child[0].role == Role::Slot &&
                            value(child[0]).role == Role::Span && value(child[0]).scale == 2);
                } else if (operand == 0x060006ef) {
                    require(ins.constraint == generic_parameter);
                    if (primitive.type == bool_type) {
                        require(child[0].role == Role::Slot && value(child[0]).role == Role::I4);
                    } else {
                        child[0] = value(child[0]);
                        require(child[0].role == Role::String && child[0].id);
                    }
                }
                if (operand == 0x060015a6)
                    require(child[0].role == Role::Provider && child[0].id && provider_type(child[0].id) == info_type);
                if (id == 0x06003a16 || id == 0x06003a17) require(child[0].role == Role::Pool && width == 2);
                if (id == 0x06003a17)
                    require(child[1].role == Role::CharArray && owner_of(child[1].id) == child[1].bits);
                if (numeric_service(id)) {
                    if (observer) observer(graph.image_, target, ins, next, "service");
                    const auto v = intrinsic(id, operand, child);
                    if (v.role != Role::Empty) push(v);
                    break;
                }
                if (depth <= 1) fail(7, "interpolation numeric depth limit");
                if (observer) observer(graph.image_, target, ins, next, "enter");
                if (operand == 0x0a000437 || operand == 0x0a000430 || operand == 0x0a000009)
                    child[1].scale = 2;
                if (operand == 0x0a000130) child[1].scale = 4;
                if (id == 0x06008369) bitcast_byte_source = operand == 0x2b000a6f;
                const auto child_width = operand == 0x2b000434 || operand == 0x2b000453 ||
                    operand == 0x0a000010 || operand == 0x2b00088d ? 1u :
                    operand == 0x0a0007fb || operand == 0x0a0007fa || operand == 0x0a000130 ? 4u :
                    operand == 0x2b000235 || operand == 0x2b0000b0 ? 8u : width;
                auto result = run(next, child, depth - 1, child_width, operand);
                if (id == 0x06000966) {
                    require(!allocating_method && result.role == Role::String && result.id == output_id);
                    allocating_method = target.token;
                }
                if (id == 0x06003a16) acquire(result);
                if (id == 0x06003a17) {
                    release(child[1]);
                    // The old lease expires at the managed Return, even if a
                    // subsequent instruction aborts before the append commits.
                    if (imported_ticket && statics.live.at(imported_ticket) == child[1].bits) {
                        statics.live.erase(imported_ticket);
                        imported_ticket = 0;
                    }
                }
                method = target.token;
                offset = ins.il;
                if (observer) observer(graph.image_, target, ins, next, "return");
                if (construct) {
                    require(result.role == Role::Empty);
                    push(instance_value);
                } else if (result.role != Role::Empty) {
                    if (result.role == Role::IgnoredResult)
                        require(id == 0x060000de && pc < body.code.size() && body.code[pc].op == 0x26);
                    push(result);
                }
                break;
            }
            default: fail(5, "unsupported interpolation number opcode");
            }
        }
        fail(3, "missing interpolation numeric return");
    }
};

bool LinkedInterpolation::write(Writer& writer, StringPool& strings, NumberStatics& statics,
                                uint64_t& fuel, uint32_t depth, Observer observe) const {
    using Role = NumericRun::Role;
    if (!writing_ || writer.capacity > 0x800000u || writer.position > writer.capacity)
        throw ir::Error{7, entry_.token, 0, "interpolation output limit", &image_};
    NumericRun run{*this, strings, fuel, observe, writer.provider, writer.position, writer.capacity,
                   writer.position, {}, statics, writer.success};
    NumericRun::Arguments args{};
    NumericRun::Word result_slot;
    const NumericRun::Word span{Role::Span, 0, NumericRun::output_id, writer.capacity, 2};
    const NumericRun::Word receiver{Role::Handler};
    const auto provider = NumericRun::provider_value(writer.provider);
    const auto token = entry_.token;
    const bool ctor = token == 0x06001a95 || token == 0x06001a96;
    const bool finish_write = token == 0x06001a17 || token == 0x06001a18;
    if (ctor) {
        args[0] = receiver;
        args[1] = NumericRun::number(writer.literal_length);
        args[2] = NumericRun::number(writer.formatted_count);
        args[3] = span;
        if (token == 0x06001a96) args[4] = provider;
        args[entry_.parameter_count] = NumericRun::address(result_slot);
    } else if (finish_write) {
        args[0] = {Role::Span, 0, NumericRun::input_id, writer.argument_count, 2};
        if (token == 0x06001a18) args[1] = NumericRun::provider_value(writer.argument_provider);
        args[entry_.parameter_count - 2] = receiver;
        args[entry_.parameter_count - 1] = NumericRun::address(result_slot);
    } else {
        args[0] = receiver;
        if (token == 0x06001a9c || token == 0x06001a9d) {
            run.require(writer.source_start <= writer.source.size() &&
                        writer.source_count <= writer.source.size() - writer.source_start);
            if (writer.shared) {
                run.require(writer.destination_start <= writer.source.size() &&
                            writer.capacity <= writer.source.size() - writer.destination_start);
                run.shared = true;
                run.destination_start = writer.destination_start;
                run.appended.assign(writer.source);
            } else run.input_text = writer.source;
            args[1] = {Role::Span, uint64_t{writer.source_start} * 2,
                       writer.shared ? NumericRun::output_id : NumericRun::input_id, writer.source_count, 2};
        } else if (token == 0x06001a97 || token == 0x06001a9e || token == 0x06001a9f ||
                   token == 0x06001aa0) {
            args[1] = NumericRun::text_value(static_cast<uint32_t>(writer.value));
        } else {
            const auto& types = methods_.at(token).method_arguments;
            run.require(types.size() == 1);
            args[1] = run.argument(writer.value, types[0].kind);
        }
        if (token == 0x06001a99) args[2] = NumericRun::text_value(writer.format);
        else if (entry_.parameter_count >= 2) args[2] = NumericRun::number(static_cast<uint32_t>(writer.alignment));
        if (entry_.parameter_count == 3) args[3] = NumericRun::text_value(writer.format);
    }
    const auto result = run.run(entry_, args, depth, 2);
    run.require_released();
    if (run.shared)
        run.appended = run.appended.substr(run.destination_start + writer.position, run.position - writer.position);
    run.require(run.position - writer.position == run.appended.size() &&
                result.role == (ctor ? Role::Empty : Role::I4));
    if (ctor || finish_write) writer.out = run.u32(result_slot);
    writer.position = run.position;
    writer.success = run.success;
    writer.fragment = std::move(run.appended);
    return !ctor && run.u32(result) != 0;
}

LinkedInterpolation::LinkedInterpolation(const Module& core)
    : image_(core.image), entry_(definition(image_, 0x06004bff)) {
    check(known_image(image_) && entry_.type == "System.Text.ValueStringBuilder" && entry_.name == ".ctor",
          "unsupported character buffer implementation");
    const auto& dispose = definition(image_, 0x06004c15);
    check(dispose.type == entry_.type && dispose.name == "Dispose", "invalid buffer disposal method");
    prepare_numeric(core, entry_);
    prepare_numeric(core, dispose);
}

// The diagnostic graph resolves ISpanFormattable.TryFormat against Int32.
// Keep its signed values on the same numeric IL path as ordinary interpolation.
LinkedInterpolation::LinkedInterpolation(const Module& core, const Method& formatter)
    : image_(core.image), entry_(formatter) {
    check(known_image(image_) && &entry_ == &definition(image_, primitive_receiver(8).try_format) &&
          entry_.type == "System.Int32" && entry_.name == "TryFormat", "unsupported signed formatter");
    auto& tags = methods_[entry_.token].storage;
    tags = {2u, 8u};
    bytes_ += tags.size();
    prepare_numeric(core, entry_);
}

void LinkedInterpolation::builder_buffer(const Method& target, uint32_t capacity, Buffer& buffer,
                                          StringPool& strings, NumberStatics& statics, uint64_t& fuel,
                                          uint32_t depth, BuilderObserver observe) const {
    using Role = NumericRun::Role;
    NumericRun run{*this, strings, fuel, std::move(observe), 0, 0, capacity, 0, {}, statics};
    run.method = target.token;
    NumericRun::Arguments args{};
    args[0] = {Role::Handler};
    const bool initialize = &target == &entry_;
    if (initialize) {
        run.require(!buffer.ticket && !buffer.owner && capacity <= 4096);
        args[1] = NumericRun::number(capacity);
    } else {
        run.require(&target == &definition(image_, 0x06004c15) && buffer.ticket && buffer.owner &&
                    statics.live.count(buffer.ticket) && statics.live.at(buffer.ticket) == buffer.owner);
        run.handler_array = run.array_value(buffer.owner);
        run.acquire(run.handler_array);
        run.imported_ticket = buffer.ticket;
    }
    const auto result = run.run(target, args, depth, 2);
    run.require(result.role == Role::Empty && !run.position);
    if (initialize) {
        run.require(run.handler_span.role == Role::Span && run.handler_span.count >= capacity &&
                    run.handler_array.role == Role::CharArray);
        run.export_buffer(buffer);
    } else {
        run.require(run.handler_array.role == Role::Null && !run.imported_ticket);
        run.require_released();
        buffer = {};
    }
}

const Method& LinkedInterpolation::pool_shared_target() const { return definition(image_, 0x060039d8); }
const Method& LinkedInterpolation::pool_rent_target() const { return definition(image_, 0x06003a16); }
const Method& LinkedInterpolation::pool_return_target() const { return definition(image_, 0x06003a17); }

void LinkedInterpolation::pool_get_shared(StringPool& strings, NumberStatics& statics, uint64_t& fuel,
                                          uint32_t depth, BuilderObserver observe) const {
    using Role = NumericRun::Role;
    NumericRun run{*this, strings, fuel, std::move(observe), 0, 0, 0, 0, {}, statics};
    const auto& target = definition(image_, 0x060039d8);
    run.method = target.token;
    NumericRun::Arguments args{};
    const auto result = run.run(target, args, depth, 2);
    run.require(result.role == Role::Pool);
    run.require_released();
}

uint32_t LinkedInterpolation::pool_rent_chars(uint32_t min_length, uint32_t& ticket, StringPool& strings,
                                              NumberStatics& statics, uint64_t& fuel, uint32_t depth,
                                              BuilderObserver observe) const {
    using Role = NumericRun::Role;
    NumericRun run{*this, strings, fuel, std::move(observe), 0, 0, min_length, 0, {}, statics};
    const auto& target = definition(image_, 0x06003a16);
    run.method = target.token;
    NumericRun::Arguments args{};
    args[0] = {Role::Pool, 1};
    args[1] = NumericRun::number(min_length);
    auto result = run.run(target, args, depth, 2);
    run.require(result.role == Role::CharArray && result.bits && result.bits <= UINT32_MAX);
    run.acquire(result);
    run.handler_array = result;
    run.handler_span = {Role::Span, 0, result.id, result.count, 2};
    Buffer exported{};
    run.export_buffer(exported);
    ticket = exported.ticket;
    return exported.owner;
}

void LinkedInterpolation::pool_return_chars(uint32_t ticket, StringPool& strings, NumberStatics& statics,
                                            uint64_t& fuel, uint32_t depth, BuilderObserver observe) const {
    using Role = NumericRun::Role;
    NumericRun run{*this, strings, fuel, std::move(observe), 0, 0, 0, 0, {}, statics};
    const auto& target = definition(image_, 0x06003a17);
    run.method = target.token;
    const auto entry = statics.live.find(ticket);
    run.require(entry != statics.live.end());
    NumericRun::Arguments args{};
    args[0] = {Role::Pool, 1};
    args[1] = run.array_value(entry->second);
    run.acquire(args[1]);
    args[2] = NumericRun::number(0);
    statics.live.erase(entry);
    const auto result = run.run(target, args, depth, 2);
    run.require(result.role == Role::Empty);
    run.release(args[1]);
    run.require_released();
}

void LinkedInterpolation::pool_call(const Method& target, uint32_t ticket, StringPool& strings,
                                    NumberStatics& statics, uint64_t& fuel, uint32_t depth, Observer observe) const {
    using Role = NumericRun::Role;
    NumericRun run{*this, strings, fuel, observe, 0, 0, 0, 0, {}, statics};
    run.method = target.token;
    NumericRun::Arguments args{};
    if (ticket) {
        const auto entry = statics.live.find(ticket);
        run.require(entry != statics.live.end() && target.token == 0x06003a17);
        args[0] = {Role::Pool, 1};
        args[1] = run.array_value(entry->second);
        run.acquire(args[1]);
        args[2] = NumericRun::number(0);
        // Clear already nulled its field. A failing Return cannot make
        // another copy of this descriptor the owner of the same array.
        statics.live.erase(entry);
    }
    const auto result = run.run(target, args, depth, 2);
    if (ticket) {
        run.require(result.role == Role::Empty);
        run.release(args[1]);
    } else run.require(result.role == Role::Pool);
    run.require_released();
}

void LinkedInterpolation::construct(uint32_t literal_length, uint32_t formatted_count, uint32_t provider,
                                     uint32_t capacity, Buffer& buffer, StringPool& strings, NumberStatics& statics,
                                     uint64_t& fuel, uint32_t depth, Observer observe) const {
    using Role = NumericRun::Role;
    NumericRun run{*this, strings, fuel, observe, provider, 0, capacity, 0, {}, statics};
    run.method = entry_.token;
    const auto supplied = entry_.token == 0x060082b5;
    run.require(!buffer.ticket && (supplied || (!buffer.owner && !capacity && !buffer.start)));
    if (buffer.owner) {
        const auto size = statics.characters.size(buffer.owner);
        run.require(buffer.start <= size && capacity <= size - buffer.start);
    } else run.require(!capacity && !buffer.start);
    NumericRun::Arguments args{};
    args[0] = {Role::Handler};
    args[1] = NumericRun::number(literal_length);
    args[2] = NumericRun::number(formatted_count);
    if (entry_.parameter_count >= 3) args[3] = NumericRun::provider_value(provider);
    if (supplied) args[4] = {Role::Span, 0, NumericRun::output_id, capacity, 2};
    const auto result = run.run(entry_, args, depth, 2);
    run.require(result.role == Role::Empty && !run.position && run.handler_span.role == Role::Span &&
                run.handler_array.role == (supplied ? Role::Null : Role::CharArray));
    run.export_buffer(buffer);
}

std::u16string LinkedInterpolation::append(uint64_t value, uint32_t format, int32_t alignment, uint32_t provider,
                                           uint32_t written, uint32_t available, Buffer& buffer, StringPool& strings,
                                           NumberStatics& statics, uint64_t& fuel, uint32_t depth, Observer observe) const {
    using Role = NumericRun::Role;
    if (!numeric_ || written > 0x800000u || available > 0x800000u - written ||
        alignment < -0x800000 || alignment > 0x800000)
        throw ir::Error{7, entry_.token, 0, "interpolation output limit", &image_};
    NumericRun run{*this, strings, fuel, observe, provider, written, written + available, written, {}, statics};
    run.method = entry_.token;
    run.handler_span = {Role::Span, 0, NumericRun::output_id, written + available, 2};
    if (buffer.ticket) {
        run.require(buffer.owner && !buffer.start && statics.live.at(buffer.ticket) == buffer.owner);
        run.imported_ticket = buffer.ticket;
        run.handler_array = run.array_value(buffer.owner);
        run.acquire(run.handler_array);
        run.handler_span.id = run.handler_array.id;
    } else if (buffer.owner) {
        const auto size = statics.characters.size(buffer.owner);
        run.require(buffer.start <= size && run.limit <= size - buffer.start);
        run.initial_owner = buffer.owner;
        run.initial_start = buffer.start;
    }
    NumericRun::Arguments args{};
    args[0] = {Role::Handler};
    const auto& storage = methods_.at(entry_.token).storage;
    const bool aligned_text = entry_.token == 0x060082c4 || entry_.token == 0x060082c5;
    const bool is_text = entry_.token == 0x060082bb || entry_.token == 0x060082c2 || aligned_text ||
                      (storage.size() > 1 && storage[1] == 14);
    const bool large = storage.size() > 1 && (storage[1] == 10 || storage[1] == 11);
    args[1] = run.argument(value, is_text ? Kind::String : large ? Kind::I64 : Kind::I32);
    if (entry_.token == 0x060082c0 || entry_.token == 0x060082c1) {
        run.input_text = buffer.source;
        args[1] = {Role::Span, 0, NumericRun::input_id, static_cast<uint32_t>(buffer.source.size()), 2};
    }
    if (entry_.token == 0x060082bd) args[2] = NumericRun::text_value(format);
    if (entry_.token == 0x060082be || entry_.token == 0x060082bf || entry_.token == 0x060082c1 || aligned_text)
        args[2] = NumericRun::number(static_cast<uint32_t>(alignment));
    if (entry_.token == 0x060082bf || entry_.token == 0x060082c1 || aligned_text)
        args[3] = NumericRun::text_value(format);
    const auto result = run.run(entry_, args, depth, 2);
    run.require(result.role == Role::Empty && run.position >= written && run.position <= run.handler_span.count);
    run.export_buffer(buffer);
    const auto length = run.position - written;
    if (buffer.owner)
        return std::u16string(statics.characters.array(buffer.owner).substr(buffer.start + written, length));
    run.require(length == run.appended.size());
    return std::move(run.appended);
}

uint32_t LinkedInterpolation::integer_text(uint64_t bits, uint32_t format, uint32_t provider, StringPool& strings,
                                            NumberStatics& statics, uint64_t& fuel, uint32_t depth,
                                            Observer observe) const {
    using Role = NumericRun::Role;
    NumericRun run{*this, strings, fuel, observe, provider, 0, 0, 0, {}, statics};
    run.method = entry_.token;
    const auto& slots = run.primitive.text;
    run.require(entry_.token && std::find(slots.begin(), slots.end(), entry_.token) != slots.end());
    const bool wide = run.primitive.type == long_type || run.primitive.type == ulong_type;
    auto self = run.argument(bits, wide ? Kind::I64 : Kind::I32);
    NumericRun::Arguments args{};
    args[0] = NumericRun::address(self);
    if (entry_.token == slots[1] || entry_.token == slots[3]) args[1] = NumericRun::text_value(format);
    if (entry_.token == slots[2]) args[1] = NumericRun::provider_value(provider);
    if (entry_.token == slots[3]) args[2] = NumericRun::provider_value(provider);
    const auto result = run.run(entry_, args, depth, 2);
    run.require_released();
    run.require(!run.allocating_method && result.role == Role::String && result.id && result.id != NumericRun::output_id);
    return result.id;
}

bool LinkedInterpolation::try_format(uint64_t bits, uint32_t provider, uint32_t capacity,
                                     const Buffer& buffer, uint32_t& count, StringPool& strings,
                                     NumberStatics& statics, uint64_t& fuel, uint32_t depth, Observer observe) const {
    return try_format_observed(bits, provider, capacity, buffer, count, strings, statics, fuel, depth, observe);
}

bool LinkedInterpolation::try_format_observed(uint64_t bits, uint32_t provider, uint32_t capacity,
                                              const Buffer& buffer, uint32_t& count, StringPool& strings,
                                              NumberStatics& statics, uint64_t& fuel, uint32_t depth,
                                              BuilderObserver observe) const {
    using Role = NumericRun::Role;
    NumericRun run{*this, strings, fuel, std::move(observe), provider, 0, capacity, 0, {}, statics};
    run.method = entry_.token;
    run.require(run.primitive.try_format == entry_.token && !buffer.ticket);
    if (buffer.owner) {
        const auto size = statics.characters.size(buffer.owner);
        run.require(buffer.start <= size && capacity <= size - buffer.start);
        run.initial_owner = buffer.owner;
        run.initial_start = buffer.start;
    } else run.require(!capacity && !buffer.start);
    // Keep both spans borrowed until the call returns. In particular, the
    // format can be a slice of the destination. The callee controls all stores.
    run.input_text = buffer.source;
    NumericRun::Arguments args{};
    NumericRun::Word written{};
    // A frame-local slot supplies the managed receiver address.
    const bool wide = run.primitive.type == long_type || run.primitive.type == ulong_type;
    auto self = run.argument(bits, wide ? Kind::I64 : Kind::I32);
    args[0] = NumericRun::address(self);
    args[1] = {Role::Span, 0, NumericRun::output_id, capacity, 2};
    args[2] = NumericRun::address(written);
    args[3] = {Role::Span, 0, NumericRun::input_id, static_cast<uint32_t>(buffer.source.size()), 2};
    args[4] = NumericRun::provider_value(provider);
    const auto result = run.run(entry_, args, depth, 2);
    run.require_released();
    run.require(result.role == Role::I4 && written.role == Role::I4 && run.u32(written) <= capacity);
    count = run.u32(written);
    return run.u32(result) != 0;
}

}  // namespace novaclr::vm::typed
