#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/call_stack.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/static_state.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace {

using namespace novaclr;
using U8 = std::uint8_t;
using U16 = std::uint16_t;
using U32 = std::uint32_t;
using U64 = std::uint64_t;
using I32 = std::int32_t;

void check(bool ok, const char* msg, int line) {
    if (!ok) {
        std::fprintf(stderr, "borrow_stack_growth_test.cpp:%d: %s\n", line, msg);
        std::exit(1);
    }
}

#define CHECK(cond, msg) check((cond), (msg), __LINE__)

std::vector<U8> read_file(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    const std::streamoff size = stream.tellg();
    CHECK(size > 0 && size <= 64 * 1024 * 1024, "invalid framework file size");
    std::vector<U8> data(static_cast<std::size_t>(size));
    CHECK(static_cast<bool>(stream.seekg(0).read(reinterpret_cast<char*>(data.data()), size)),
          "framework read failed");
    return data;
}

Bytes view(const std::vector<U8>& data) {
    return {data.data(), static_cast<U32>(data.size())};
}

// Self-contained ECMA-335 PE32/CLI fixture covering:
//   Suite A (TEST-078.4): Deep recursive stack growth (depth >= 40) holding both
//     a caller frame byref and a returned array interior ref across GC.Collect()
//     and stress GC, plus negative local-escape refusal.
//   Suite B (TEST-078.6): Fat method headers WITHOUT InitLocals ([SkipLocalsInit])
//     with a 2-reference-field struct `Pair { Box First; Box Second; }`:
//       - SkipInitNormal: writes First -> GC -> writes Second -> GC -> reads both
//       - SkipInitFilterReadsFirst: writes First -> GC -> throws inside try ->
//         filter calls GC.Collect() and reads First.Value while Second is unwritten
//       - SkipInitFilterReadsUnwrittenSecond (negative): filter reads unwritten
//         Second.Value -> MUST reject at prepare with Error::Unsupported.
struct BorrowGrowthAssembly {
    std::vector<U8> pe;
    U32 m_drive_growth = 0;
    U32 m_escape_local = 0;
    U32 m_skip_normal = 0;
    U32 m_skip_filter_ok = 0;
    U32 m_skip_filter_bad = 0;

    explicit BorrowGrowthAssembly(const loader::FrameworkInput& runtime_fx) {
        std::vector<U8> strings(1, 0);
        auto add_str = [&](const char* s) -> U16 {
            const auto off = static_cast<U16>(strings.size());
            while (*s) strings.push_back(static_cast<U8>(*s++));
            strings.push_back(0);
            return off;
        };
        std::vector<U8> blobs(1, 0);
        auto add_blob = [&](const std::vector<U8>& data) -> U16 {
            const auto off = static_cast<U16>(blobs.size());
            CHECK(data.size() < 128, "blob too large");
            blobs.push_back(static_cast<U8>(data.size()));
            blobs.insert(blobs.end(), data.begin(), data.end());
            return off;
        };

        const auto& rt_tables = runtime_fx.image().tables();
        const U16 rt_maj = static_cast<U16>(rt_tables.column(0x20000001u, 1));
        const U16 rt_min = static_cast<U16>(rt_tables.column(0x20000001u, 2));
        const U16 rt_bld = static_cast<U16>(rt_tables.column(0x20000001u, 3));
        const U16 rt_rev = static_cast<U16>(rt_tables.column(0x20000001u, 4));
        const auto rt_tok = runtime_fx.token();
        const U16 rt_pkt = add_blob({rt_tok.begin(), rt_tok.end()});

        // Signatures (TypeDef 2 = Box -> coded (2<<2)|0 = 0x08; TypeDef 3 = Pair -> coded (3<<2)|0 = 0x0c)
        const U16 sig_obj_ctor = add_blob({0x20, 0x00, 0x01});
        const U16 sig_gc_collect = add_blob({0x00, 0x00, 0x01});
        const U16 sig_box_ctor = add_blob({0x20, 0x01, 0x01, 0x08});
        const U16 sig_f_i32 = add_blob({0x06, 0x08});
        const U16 sig_f_box = add_blob({0x06, 0x12, 0x08});
        const U16 sig_elem = add_blob({0x00, 0x02, 0x10, 0x08, 0x1d, 0x08, 0x08});
        const U16 sig_deep = add_blob({0x00, 0x03, 0x08, 0x10, 0x08, 0x10, 0x08, 0x08});
        const U16 sig_i32_i32 = add_blob({0x00, 0x01, 0x08, 0x08});
        const U16 sig_escape = add_blob({0x00, 0x01, 0x10, 0x08, 0x08});
        const U16 sig_write_both = add_blob({0x00, 0x01, 0x01, 0x10, 0x11, 0x0c});

        // Local signatures (StandAloneSig 1..3)
        const U16 lsig_deep = add_blob({0x07, 0x01, 0x08});                                 // 0x11000001: (int)
        const U16 lsig_drive = add_blob({0x07, 0x04, 0x1d, 0x08, 0x10, 0x08, 0x08, 0x08});  // 0x11000002: (int[], ref int, int, int)
        const U16 lsig_pair = add_blob({0x07, 0x02, 0x11, 0x0c, 0x08});                     // 0x11000003: (Pair, int)

        const U16 s_mod = add_str("BorrowGrowth.dll");
        const U16 s_asm = add_str("BorrowGrowth");
        const U16 s_rt = add_str("System.Runtime");
        const U16 s_sys = add_str("System");
        const U16 s_obj = add_str("Object");
        const U16 s_vt = add_str("ValueType");
        const U16 s_gc = add_str("GC");
        const U16 s_i32 = add_str("Int32");
        const U16 s_ctor = add_str(".ctor");
        const U16 s_collect = add_str("Collect");
        const U16 s_ns = add_str("Nova.BorrowTests");
        const U16 s_module = add_str("<Module>");
        const U16 s_box = add_str("Box");
        const U16 s_pair = add_str("Pair");
        const U16 s_ex = add_str("Exercises");
        const U16 s_val = add_str("Value");
        const U16 s_first = add_str("First");
        const U16 s_second = add_str("Second");

        // Prepare PE image buffer and write method bodies starting at RVA 0x2080 (4-byte aligned).
        pe.assign(0x3200, 0);
        auto w = [&](U32 off, U32 val, U32 width = 4) {
            for (U32 i = 0; i < width; ++i) pe[off + i] = static_cast<U8>(val >> (8 * i));
        };
        U32 cur_rva = 0x2080u;
        auto align_rva4 = [&] { cur_rva = (cur_rva + 3u) & ~3u; };

        auto emit_tiny = [&](const std::vector<U8>& il) -> U32 {
            CHECK(il.size() < 64, "tiny body overflow");
            align_rva4();
            const U32 rva = cur_rva;
            const U32 off = 0x200u + (rva - 0x2000u);
            pe[off] = static_cast<U8>((il.size() << 2) | 2u);
            std::memcpy(pe.data() + off + 1, il.data(), il.size());
            cur_rva += 1u + static_cast<U32>(il.size());
            return rva;
        };

        struct FilterClause {
            U32 try_off;
            U32 try_len;
            U32 handler_off;
            U32 handler_len;
            U32 filter_off;
        };

        auto emit_fat = [&](const std::vector<U8>& il, U16 max_stack, U32 local_sig,
                            bool init_locals, const FilterClause* clause = nullptr) -> U32 {
            align_rva4();
            const U32 rva = cur_rva;
            const U32 off = 0x200u + (rva - 0x2000u);
            U16 flags = 0x3003u; // FatFormat (3) | HeaderSize=3 (0x3000)
            if (init_locals) flags |= 0x0010u;
            if (clause) flags |= 0x0008u; // MoreSects
            w(off + 0, flags, 2);
            w(off + 2, max_stack, 2);
            w(off + 4, static_cast<U32>(il.size()), 4);
            w(off + 8, local_sig, 4);
            std::memcpy(pe.data() + off + 12, il.data(), il.size());
            U32 pos = 12u + static_cast<U32>(il.size());
            if (clause) {
                pos = (pos + 3u) & ~3u;
                // Fat EH section header: kind = 0x41 (EHTable | FatFormat), size = 4 + 24 = 28.
                w(off + pos, 0x41u | (28u << 8), 4);
                pos += 4;
                w(off + pos + 0, 1u, 4);                   // COR_ILEXCEPTION_CLAUSE_FILTER
                w(off + pos + 4, clause->try_off, 4);
                w(off + pos + 8, clause->try_len, 4);
                w(off + pos + 12, clause->handler_off, 4);
                w(off + pos + 16, clause->handler_len, 4);
                w(off + pos + 20, clause->filter_off, 4);
                pos += 24;
            }
            cur_rva += pos;
            return rva;
        };

        auto put_u32 = [](std::vector<U8>& buf, U32 val) {
            for (U32 i = 0; i < 4; ++i) buf.push_back(static_cast<U8>(val >> (8 * i)));
        };

        // MethodDef tokens (assigned in exact push order below):
        constexpr U32 tok_box_ctor = 0x06000001u;
        constexpr U32 tok_elem = 0x06000002u;
        constexpr U32 tok_deep = 0x06000003u;
        constexpr U32 tok_drive = 0x06000004u;
        constexpr U32 tok_escape = 0x06000005u;
        constexpr U32 tok_write_both = 0x06000006u;
        constexpr U32 tok_skip_normal = 0x06000007u;
        constexpr U32 tok_skip_filter_ok = 0x06000008u;
        constexpr U32 tok_skip_filter_bad = 0x06000009u;

        constexpr U32 f_box_val = 0x04000001u;
        constexpr U32 f_pair_first = 0x04000002u;
        constexpr U32 f_pair_second = 0x04000003u;
        constexpr U32 mref_obj_ctor = 0x0a000001u;
        constexpr U32 mref_gc_collect = 0x0a000002u;
        constexpr U32 tref_i32 = 0x01000004u;

        m_drive_growth = tok_drive;
        m_escape_local = tok_escape;
        m_skip_normal = tok_skip_normal;
        m_skip_filter_ok = tok_skip_filter_ok;
        m_skip_filter_bad = tok_skip_filter_bad;

        // 1. Box::.ctor(int v)
        std::vector<U8> il_box_ctor = {0x02, 0x28};
        put_u32(il_box_ctor, mref_obj_ctor);
        il_box_ctor.push_back(0x02);
        il_box_ctor.push_back(0x03);
        il_box_ctor.push_back(0x7d); // stfld Box.Value
        put_u32(il_box_ctor, f_box_val);
        il_box_ctor.push_back(0x2a);
        const U32 rva_box_ctor = emit_tiny(il_box_ctor);

        // 2. Elem(int[] arr, int idx) -> ref int
        std::vector<U8> il_elem = {0x02, 0x03, 0x8f}; // ldelema System.Int32
        put_u32(il_elem, tref_i32);
        il_elem.push_back(0x2a);
        const U32 rva_elem = emit_tiny(il_elem);

        // 3. DeepBorrow(ref int callerSlot, ref int arrayElem, int depth)
        std::vector<U8> il_deep;
        il_deep.push_back(0x04); // ldarg.2 (depth)
        il_deep.push_back(0x2d); // brtrue.s -> L_rec
        const std::size_t br_rec_off = il_deep.size();
        il_deep.push_back(0x00); // patched below
        const std::size_t after_br = il_deep.size();
        // Base case: GC.Collect(); callerSlot += 10; arrayElem += 100; return callerSlot + arrayElem;
        il_deep.push_back(0x28); put_u32(il_deep, mref_gc_collect);
        il_deep.insert(il_deep.end(), {0x02, 0x02, 0x4a, 0x1f, 0x0a, 0x58, 0x54}); // callerSlot += 10
        il_deep.insert(il_deep.end(), {0x03, 0x03, 0x4a, 0x1f, 0x64, 0x58, 0x54}); // arrayElem += 100
        il_deep.insert(il_deep.end(), {0x02, 0x4a, 0x03, 0x4a, 0x58, 0x2a});
        // L_rec: frameLocal = depth; return DeepBorrow(ref callerSlot, ref arrayElem, depth - 1) + frameLocal;
        const std::size_t rec_off = il_deep.size();
        il_deep[br_rec_off] = static_cast<U8>(rec_off - after_br);
        il_deep.insert(il_deep.end(), {0x04, 0x0a}); // ldarg.2; stloc.0
        il_deep.insert(il_deep.end(), {0x02, 0x03, 0x04, 0x17, 0x59, 0x28});
        put_u32(il_deep, tok_deep);
        il_deep.insert(il_deep.end(), {0x06, 0x58, 0x2a}); // ldloc.0; add; ret
        const U32 rva_deep = emit_fat(il_deep, 6, 0x11000001u, true);

        // 4. DriveStackGrowth(int depth)
        std::vector<U8> il_drive;
        // arr = new int[3]; arr[1] = 7; interior = ref Elem(arr, 1); arr = null;
        il_drive.push_back(0x19); // ldc.i4.3
        il_drive.push_back(0x8d); put_u32(il_drive, tref_i32); // newarr int32
        il_drive.push_back(0x0a); // stloc.0 (arr)
        il_drive.insert(il_drive.end(), {0x06, 0x17, 0x1d, 0x9e}); // arr[1] = 7 (stelem.i4)
        il_drive.insert(il_drive.end(), {0x06, 0x17, 0x28}); put_u32(il_drive, tok_elem);
        il_drive.push_back(0x0b); // stloc.1 (interior)
        il_drive.insert(il_drive.end(), {0x14, 0x0a}); // arr = null (sole root is interior!)
        il_drive.insert(il_drive.end(), {0x1b, 0x0c}); // callerLocal = 5 (stloc.2)
        // sum = DeepBorrow(ref callerLocal, ref interior, depth)
        il_drive.insert(il_drive.end(), {0x12, 0x02, 0x07, 0x02, 0x28}); put_u32(il_drive, tok_deep);
        il_drive.push_back(0x0d); // stloc.3 (sum)
        // GC.Collect() after unwind while interior still roots arr
        il_drive.push_back(0x28); put_u32(il_drive, mref_gc_collect);
        // return sum * 1000 + callerLocal * 10 + (interior - 100)
        il_drive.push_back(0x09); // ldloc.3 (sum)
        il_drive.push_back(0x20); put_u32(il_drive, 1000u);
        il_drive.push_back(0x5a); // mul
        il_drive.insert(il_drive.end(), {0x08, 0x1f, 0x0a, 0x5a, 0x58}); // + callerLocal * 10
        il_drive.insert(il_drive.end(), {0x07, 0x4a, 0x1f, 0x64, 0x59, 0x58, 0x2a}); // + (interior - 100); ret
        const U32 rva_drive = emit_fat(il_drive, 6, 0x11000002u, true);

        // 5. EscapeLocal(int x) -> ref int (negative: returns address of parameter)
        const std::vector<U8> il_escape = {0x0f, 0x00, 0x2a}; // ldarga.s 0; ret
        const U32 rva_escape = emit_tiny(il_escape);

        // 6. WriteBoth(out Pair p): p.First = new Box(37); GC.Collect(); p.Second = new Box(51); ret;
        std::vector<U8> il_write_both;
        il_write_both.insert(il_write_both.end(), {0x02, 0x1f, 0x25, 0x73}); put_u32(il_write_both, tok_box_ctor);
        il_write_both.push_back(0x7d); put_u32(il_write_both, f_pair_first);
        il_write_both.push_back(0x28); put_u32(il_write_both, mref_gc_collect);
        il_write_both.insert(il_write_both.end(), {0x02, 0x1f, 0x33, 0x73}); put_u32(il_write_both, tok_box_ctor);
        il_write_both.push_back(0x7d); put_u32(il_write_both, f_pair_second);
        il_write_both.push_back(0x2a);
        const U32 rva_write_both = emit_tiny(il_write_both);

        // 7. SkipInitNormal(int x) [init_locals = false!]:
        //    Pair p; WriteBoth(out p); GC.Collect(); return p.First.Value * 100 + p.Second.Value + x;
        std::vector<U8> il_skip_normal;
        il_skip_normal.insert(il_skip_normal.end(), {0x12, 0x00, 0x28}); put_u32(il_skip_normal, tok_write_both);
        il_skip_normal.push_back(0x28); put_u32(il_skip_normal, mref_gc_collect);
        il_skip_normal.insert(il_skip_normal.end(), {0x12, 0x00, 0x7b}); put_u32(il_skip_normal, f_pair_first);
        il_skip_normal.push_back(0x7b); put_u32(il_skip_normal, f_box_val);
        il_skip_normal.insert(il_skip_normal.end(), {0x1f, 0x64, 0x5a}); // * 100
        il_skip_normal.insert(il_skip_normal.end(), {0x12, 0x00, 0x7b}); put_u32(il_skip_normal, f_pair_second);
        il_skip_normal.push_back(0x7b); put_u32(il_skip_normal, f_box_val);
        il_skip_normal.insert(il_skip_normal.end(), {0x58, 0x02, 0x58, 0x2a}); // + x; ret
        const U32 rva_skip_normal = emit_fat(il_skip_normal, 6, 0x11000003u, false);

        // 8 & 9. SkipInitFilterReadsFirst (field = First) & SkipInitFilterReadsUnwrittenSecond (field = Second)
        //        BOTH have init_locals = false ([SkipLocalsInit]):
        //        Pair p; // uninitialized!
        //        p.First = new Box(37);
        //        GC.Collect();
        //        try {
        //            if (x == 0) throw null;  // p.Second is STILL unwritten!
        //            p.Second = new Box(51);
        //            res = p.First.Value * 100 + p.Second.Value;
        //            leave L_end;
        //        }
        //        filter {
        //            GC.Collect();
        //            endfilter (p.<filter_field>.Value == 37);
        //        }
        //        catch {
        //            GC.Collect();
        //            res = p.First.Value + 1000;
        //            leave L_end;
        //        }
        //        L_end: return res;
        auto emit_skip_filter = [&](U32 filter_field) -> U32 {
            std::vector<U8> il;
            // Prefix before try: p.First = new Box(37); GC.Collect();
            il.insert(il.end(), {0x12, 0x00, 0x1f, 0x25, 0x73}); put_u32(il, tok_box_ctor);
            il.push_back(0x7d); put_u32(il, f_pair_first);
            il.push_back(0x28); put_u32(il, mref_gc_collect);

            const U32 try_start = static_cast<U32>(il.size());
            // if (x != 0) goto L_write_second; throw null;
            il.push_back(0x02); // ldarg.0
            il.push_back(0x2d); il.push_back(0x02); // brtrue.s +2 (skips ldnull; throw)
            il.push_back(0x14); // ldnull
            il.push_back(0x7a); // throw
            // L_write_second: p.Second = new Box(51);
            il.insert(il.end(), {0x12, 0x00, 0x1f, 0x33, 0x73}); put_u32(il, tok_box_ctor);
            il.push_back(0x7d); put_u32(il, f_pair_second);
            // res = p.First.Value * 100 + p.Second.Value;
            il.insert(il.end(), {0x12, 0x00, 0x7b}); put_u32(il, f_pair_first);
            il.push_back(0x7b); put_u32(il, f_box_val);
            il.insert(il.end(), {0x1f, 0x64, 0x5a});
            il.insert(il.end(), {0x12, 0x00, 0x7b}); put_u32(il, f_pair_second);
            il.push_back(0x7b); put_u32(il, f_box_val);
            il.insert(il.end(), {0x58, 0x0b}); // add; stloc.1
            il.push_back(0xde); // leave.s -> L_end
            const std::size_t leave1_off = il.size();
            il.push_back(0x00);
            const U32 try_end = static_cast<U32>(il.size());

            // filter:
            const U32 filter_start = static_cast<U32>(il.size());
            il.push_back(0x26); // pop exception
            il.push_back(0x28); put_u32(il, mref_gc_collect);
            il.insert(il.end(), {0x12, 0x00, 0x7b}); put_u32(il, filter_field);
            il.push_back(0x7b); put_u32(il, f_box_val);
            il.insert(il.end(), {0x1f, 0x25, 0xfe, 0x01, 0xfe, 0x11}); // == 37; endfilter

            // handler:
            const U32 handler_start = static_cast<U32>(il.size());
            il.push_back(0x26); // pop exception
            il.push_back(0x28); put_u32(il, mref_gc_collect);
            il.insert(il.end(), {0x12, 0x00, 0x7b}); put_u32(il, f_pair_first);
            il.push_back(0x7b); put_u32(il, f_box_val);
            il.push_back(0x20); put_u32(il, 1000u);
            il.insert(il.end(), {0x58, 0x0b}); // add; stloc.1
            il.push_back(0xde); // leave.s -> L_end
            const std::size_t leave2_off = il.size();
            il.push_back(0x00);
            const U32 handler_end = static_cast<U32>(il.size());

            // L_end: return loc.1
            const U32 end_off = static_cast<U32>(il.size());
            il[leave1_off] = static_cast<U8>(end_off - (leave1_off + 1u));
            il[leave2_off] = static_cast<U8>(end_off - (leave2_off + 1u));
            il.insert(il.end(), {0x07, 0x2a}); // ldloc.1; ret

            const FilterClause clause{try_start, try_end - try_start,
                                      handler_start, handler_end - handler_start,
                                      filter_start};
            return emit_fat(il, 6, 0x11000003u, false, &clause);
        };

        const U32 rva_skip_filter_ok = emit_skip_filter(f_pair_first);
        const U32 rva_skip_filter_bad = emit_skip_filter(f_pair_second);

        // Build metadata tables
        std::vector<U8> md;
        auto put = [&](U32 pos, U32 val, U32 width = 4) {
            for (U32 i = 0; i < width; ++i) md[pos + i] = static_cast<U8>(val >> (8 * i));
        };
        auto app = [&](U32 val, U32 width = 4) {
            const auto pos = static_cast<U32>(md.size());
            md.resize(pos + width);
            put(pos, val, width);
        };
        auto app64 = [&](U64 val) {
            app(static_cast<U32>(val), 4);
            app(static_cast<U32>(val >> 32), 4);
        };
        auto align4 = [&] { while (md.size() % 4) md.push_back(0); };

        md.resize(28, 0);
        put(0, 0x424a5342u);
        put(4, 1, 2);
        put(6, 1, 2);
        put(12, 8);
        md[16] = 'v'; md[17] = '4'; md[18] = '.'; md[19] = '0';
        put(26, 5, 2);

        auto add_stream = [&](const char* name) -> U32 {
            const auto pos = static_cast<U32>(md.size());
            md.resize(pos + 8, 0);
            while (*name) md.push_back(static_cast<U8>(*name++));
            md.push_back(0);
            align4();
            return pos;
        };
        const U32 h_til = add_stream("#~");
        const U32 h_str = add_stream("#Strings");
        const U32 h_blb = add_stream("#Blob");
        const U32 h_gds = add_stream("#GUID");
        const U32 h_us = add_stream("#US");
        auto close_stream = [&](U32 hdr, U32 start) {
            align4();
            put(hdr, start);
            put(hdr + 4, static_cast<U32>(md.size()) - start);
        };

        const U32 til_start = static_cast<U32>(md.size());
        app(0, 4);
        app(0x01000002u, 4);
        constexpr U64 valid_mask = (U64{1} << 0) | (U64{1} << 1) | (U64{1} << 2) |
                                   (U64{1} << 4) | (U64{1} << 6) | (U64{1} << 10) |
                                   (U64{1} << 17) | (U64{1} << 32) | (U64{1} << 35);
        app64(valid_mask);
        app64(0);
        // Module(1), TypeRef(4), TypeDef(4), Field(3), MethodDef(9), MemberRef(2),
        // StandAloneSig(3), Assembly(1), AssemblyRef(1)
        app(1); app(4); app(4); app(3); app(9); app(2); app(3); app(1); app(1);

        // Module
        app(0, 2); app(s_mod, 2); app(1, 2); app(0, 2); app(0, 2);
        // TypeRef 1..4 in AssemblyRef 1 -> ResolutionScope = (1 << 2) | 2 = 6
        app(6, 2); app(s_obj, 2); app(s_sys, 2); // 1: System.Object
        app(6, 2); app(s_vt, 2);  app(s_sys, 2); // 2: System.ValueType
        app(6, 2); app(s_gc, 2);  app(s_sys, 2); // 3: System.GC
        app(6, 2); app(s_i32, 2); app(s_sys, 2); // 4: System.Int32
        // TypeDef 1..4
        app(0, 4);           app(s_module, 2); app(0, 2);  app(0, 2); app(1, 2); app(1, 2); // 1: <Module>
        app(0x00100101u, 4); app(s_box, 2);    app(s_ns, 2); app(5, 2); app(1, 2); app(1, 2); // 2: Box (Field 1, Method 1)
        app(0x00100109u, 4); app(s_pair, 2);   app(s_ns, 2); app(9, 2); app(2, 2); app(2, 2); // 3: Pair (Field 2..3)
        app(0x00100101u, 4); app(s_ex, 2);     app(s_ns, 2); app(5, 2); app(4, 2); app(2, 2); // 4: Exercises (Method 2..9)
        // Field 1..3
        app(0x0006u, 2); app(s_val, 2);    app(sig_f_i32, 2);
        app(0x0006u, 2); app(s_first, 2);  app(sig_f_box, 2);
        app(0x0006u, 2); app(s_second, 2); app(sig_f_box, 2);
        // MethodDef 1..9
        auto app_m = [&](U32 rva, U16 flags, U16 name, U16 sig) {
            app(rva, 4); app(0, 2); app(flags, 2); app(name, 2); app(sig, 2); app(1, 2);
        };
        app_m(rva_box_ctor,       0x1886u, s_ctor,                              sig_box_ctor);
        app_m(rva_elem,           0x0096u, add_str("Elem"),                     sig_elem);
        app_m(rva_deep,           0x0096u, add_str("DeepBorrow"),               sig_deep);
        app_m(rva_drive,          0x0096u, add_str("DriveStackGrowth"),         sig_i32_i32);
        app_m(rva_escape,         0x0096u, add_str("EscapeLocal"),              sig_escape);
        app_m(rva_write_both,     0x0096u, add_str("WriteBoth"),                sig_write_both);
        app_m(rva_skip_normal,    0x0096u, add_str("SkipInitNormal"),           sig_i32_i32);
        app_m(rva_skip_filter_ok, 0x0096u, add_str("SkipInitFilterReadsFirst"), sig_i32_i32);
        app_m(rva_skip_filter_bad,0x0096u, add_str("SkipInitFilterReadsSecond"),sig_i32_i32);
        // MemberRef 1..2
        app(9, 2);  app(s_ctor, 2);    app(sig_obj_ctor, 2);   // TypeRef 1 (Object)::ctor
        app(25, 2); app(s_collect, 2); app(sig_gc_collect, 2); // TypeRef 3 (GC)::Collect
        // StandAloneSig 1..3
        app(lsig_deep, 2);
        app(lsig_drive, 2);
        app(lsig_pair, 2);
        // Assembly
        app(0x8004u, 4); app(1, 2); app(0, 2); app(0, 2); app(0, 2);
        app(0, 4); app(0, 2); app(s_asm, 2); app(0, 2);
        // AssemblyRef (System.Runtime)
        app(rt_maj, 2); app(rt_min, 2); app(rt_bld, 2); app(rt_rev, 2);
        app(0, 4); app(rt_pkt, 2); app(s_rt, 2); app(0, 2); app(0, 2);
        close_stream(h_til, til_start);

        const U32 str_start = static_cast<U32>(md.size());
        md.insert(md.end(), strings.begin(), strings.end());
        close_stream(h_str, str_start);

        const U32 blb_start = static_cast<U32>(md.size());
        md.insert(md.end(), blobs.begin(), blobs.end());
        close_stream(h_blb, blb_start);

        const U32 guid_start = static_cast<U32>(md.size());
        for (U32 i = 0; i < 16; ++i) md.push_back(static_cast<U8>(0x21 + i));
        close_stream(h_gds, guid_start);

        const U32 us_start = static_cast<U32>(md.size());
        md.push_back(0);
        close_stream(h_us, us_start);

        CHECK(cur_rva <= 0x2600u && md.size() <= 0x2800u, "BorrowGrowth image overflow");

        // Write PE headers (1 .text section of size 0x3000 at RVA 0x2000, file offset 0x200).
        w(0, 0x5a4du, 2);
        w(60, 0x80u, 4);
        w(0x80, 0x4550u, 4);
        w(0x84, 0x014cu, 2);
        w(0x86, 1, 2);
        w(0x94, 224, 2);
        w(0x96, 0x2002u, 2);
        constexpr U32 opt = 0x98;
        w(opt + 0, 0x010bu, 2);
        w(opt + 32, 0x2000u, 4);
        w(opt + 36, 0x0200u, 4);
        w(opt + 56, 0x6000u, 4);
        w(opt + 60, 0x0200u, 4);
        w(opt + 92, 16, 4);
        w(opt + 96 + 14 * 8, 0x2000u, 4);
        w(opt + 96 + 14 * 8 + 4, 72, 4);
        constexpr U32 sec = opt + 224;
        std::memcpy(pe.data() + sec, ".text", 5);
        w(sec + 8, 0x3000u, 4);
        w(sec + 12, 0x2000u, 4);
        w(sec + 16, 0x3000u, 4);
        w(sec + 20, 0x0200u, 4);
        w(sec + 36, 0x60000020u, 4);
        constexpr U32 cli = 0x200;
        w(cli + 0, 72, 4);
        w(cli + 4, 2, 2);
        w(cli + 6, 5, 2);
        w(cli + 8, 0x2600u, 4);
        w(cli + 12, static_cast<U32>(md.size()), 4);
        w(cli + 16, 1, 4);
        std::memcpy(pe.data() + 0x800, md.data(), md.size());
    }

    Bytes bytes() const { return {pe.data(), static_cast<U32>(pe.size())}; }
};

void run(const types::BindingScope& scope, const BorrowGrowthAssembly& fixture) {
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState statics;
    runtime::ManagedServices services{table, layouts, heap, true};

    // --- Suite A (TEST-078.4): Deep recursive stack growth under active caller + array-interior borrows ---
    {
        const auto entry = table.entry({0, fixture.m_drive_growth});
        const auto plan = prepare::plan_managed(table, entry);
        const auto program = runtime::compile_calls(plan, statics);

        const I32 depth = 40;
        // Expected: base = (5+10) + (7+100) = 122; recursion adds sum(1..40) = 820 => sum = 942;
        // return = 942 * 1000 + 15 * 10 + (107 - 100) = 942157.
        interp::Execution exec{200000};
        runtime::CallStatus status{};
        const auto result = runtime::invoke_calls(program, statics, &depth, 1, exec,
                                                  {128, 2048}, &status, &services);
        CHECK(result == 942157 && !status.faulted, "stack-growth borrow result mismatch");
        CHECK(status.peak_depth >= 42 && status.collection_calls == 2 && status.stress_collections > 0,
              "stack-growth borrow did not reach depth >= 42 with explicit + stress GC");

        // After unwinding all frames, the borrowed array has zero roots and must collect cleanly.
        vm::CallStack empty_stack(1, 1);
        vm::ManagedValues empty_vals(empty_stack, heap.heap());
        const auto swept = heap.collect(statics, empty_vals);
        CHECK(swept.roots == 0 && swept.objects_freed == 1 && heap.heap().live_objects() == 0,
              "borrowed array leaked after stack-growth unwind");
    }

    // Negative control for TEST-078.4: returning parameter address must fail at prepare.
    {
        const auto escape_id = table.entry({0, fixture.m_escape_local});
        bool rejected = false;
        try {
            (void)prepare::plan_managed(table, escape_id);
        } catch (const Failure& failure) {
            rejected = true;
            CHECK(failure.code == Error::Unsupported && failure.steps == 0,
                  "local escape rejected with wrong error or steps");
        }
        CHECK(rejected, "EscapeLocal was unexpectedly admitted");
    }

    // --- Suite B (TEST-078.6): [SkipLocalsInit] 2-ref struct partial write + filter reading 1st ref ---
    CHECK(!scope.image(0).body(fixture.m_skip_normal).init_locals &&
          !scope.image(0).body(fixture.m_skip_filter_ok).init_locals &&
          !scope.image(0).body(fixture.m_skip_filter_bad).init_locals,
          "expected init_locals == false on all SkipLocalsInit fixtures");

    // B1: Normal return after partial-write GC inside WriteBoth(out Pair).
    {
        const auto id = table.entry({0, fixture.m_skip_normal});
        const auto prog = runtime::compile_calls(prepare::plan_managed(table, id), statics);
        const I32 arg = 8;
        interp::Execution exec{100000};
        runtime::CallStatus status{};
        const auto result = runtime::invoke_calls(prog, statics, &arg, 1, exec, {}, &status, &services);
        CHECK(result == 3759 && !status.faulted && status.collection_calls == 2 && status.stress_collections > 0,
              "SkipInitNormal result or GC count mismatch");
    }

    // B2: Throw into filter while Pair.Second is unwritten; filter calls GC.Collect() and reads Pair.First!
    {
        const auto id = table.entry({0, fixture.m_skip_filter_ok});
        const auto prog = runtime::compile_calls(prepare::plan_managed(table, id), statics);

        // Path 1: x == 0 -> throws before writing Pair.Second; filter GC + reads Pair.First (37) -> catch returns 1037.
        {
            const I32 zero = 0;
            interp::Execution exec{100000};
            runtime::CallStatus status{};
            const auto result = runtime::invoke_calls(prog, statics, &zero, 1, exec, {}, &status, &services);
            CHECK(result == 1037 && !status.faulted && status.filters == 1 && status.handlers == 1 &&
                  status.collection_calls == 3 && status.stress_collections > 0,
                  "SkipInitFilterReadsFirst throw/filter path mismatch");
        }
        // Path 2: x == 1 -> writes Pair.Second normally -> returns 3751 without entering filter/catch.
        {
            const I32 one = 1;
            interp::Execution exec{100000};
            runtime::CallStatus status{};
            const auto result = runtime::invoke_calls(prog, statics, &one, 1, exec, {}, &status, &services);
            CHECK(result == 3751 && !status.faulted && status.filters == 0 && status.handlers == 0 &&
                  status.collection_calls == 1 && status.stress_collections > 0,
                  "SkipInitFilterReadsFirst normal path mismatch");
        }
    }

    // B3 (Negative): Filter attempts to read unwritten Pair.Second -> MUST reject at prepare!
    {
        const auto bad_id = table.entry({0, fixture.m_skip_filter_bad});
        bool rejected = false;
        try {
            (void)prepare::plan_managed(table, bad_id);
        } catch (const Failure& failure) {
            rejected = true;
            CHECK(failure.code == Error::Unsupported && failure.steps == 0 &&
                  failure.token == fixture.m_skip_filter_bad,
                  "unwritten field read in [SkipLocalsInit] filter rejected with wrong diagnostics");
        }
        CHECK(rejected, "unwritten field read in [SkipLocalsInit] filter was unexpectedly admitted");
    }

    // Final heap drain verification.
    vm::CallStack empty_stack(1, 1);
    vm::ManagedValues empty_vals(empty_stack, heap.heap());
    (void)heap.collect(statics, empty_vals);
    CHECK(heap.heap().live_objects() == 0, "objects leaked at end of borrow_stack_growth_test");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        CHECK(argc == 2, "usage: borrow_stack_growth_test <framework-dir>");
        const std::filesystem::path fx(argv[1]);
        const loader::FrameworkInput core(view(read_file(fx / "System.Private.CoreLib.dll")),
                                          "win-x64", loader::FrameworkRole::CoreLib);
        const loader::FrameworkInput rt(view(read_file(fx / "System.Runtime.dll")),
                                        "win-x64", loader::FrameworkRole::Runtime);
        const BorrowGrowthAssembly fixture(rt);
        const metadata::CliImage user(fixture.bytes());
        const types::BindingScope scope({&user, &core.image(), &rt.image()}, {&core, &rt});
        run(scope, fixture);
        std::puts("Borrow stack-growth (depth 40+) and [SkipLocalsInit] partial-write filter OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "Failure code=%d image=%u token=%08X IL=%u: %s\n",
                     static_cast<int>(failure.code), failure.image_index, failure.token,
                     failure.il_offset, failure.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
