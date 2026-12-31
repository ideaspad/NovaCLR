"use strict";
// Fresh-process Node benchmark runner for tests/kernel/cost/matrix.py (Wasm32 Release).
// Usage: node matrix_wasm_runner.cjs <module.js> <cell> <dll_path>
const fs = require("fs");
const path = require("path");

function check(ok, msg) {
    if (!ok) {
        throw new Error(msg);
    }
}

function readSum(rt) {
    const lo = BigInt(rt._bench_last_sum_lo() >>> 0);
    const hi = BigInt(rt._bench_last_sum_hi() | 0);
    return (hi << 32n) | lo;
}

async function main() {
    const [, , modPath, cell, dllPath] = process.argv;
    check(modPath && cell && dllPath, "usage: node matrix_wasm_runner.cjs <module.js> <cell> <dll>");
    const factory = require(path.resolve(modPath));
    const pe = fs.readFileSync(path.resolve(dllPath));
    const rt = await factory();
    const initialMem = rt.HEAPU8.byteLength;

    const ptr = rt._malloc(pe.length);
    check(ptr !== 0, "wasm malloc failed");
    rt.HEAPU8.set(pe, ptr);

    const out = {
        hz: 1000000000,
        cell,
        node_version: process.version,
        wasm_linear_memory_initial_bytes: initialMem,
    };

    if (cell === "wasm_startup_single" || cell === "wasm_startup_pair") {
        const single = cell === "wasm_startup_single" ? 1 : 0;
        const t0 = process.hrtime.bigint();
        const rc = rt._bench_startup_once(ptr, pe.length, single);
        const dt = process.hrtime.bigint() - t0;
        check(rc === 0, `bench_startup_once failed at line ${rc}`);
        out.startup_ticks = Number(dt);
        out.results = [4, 10];
    } else if (cell === "wasm_interp_empty" || cell === "wasm_interp_native" ||
               cell === "wasm_interp_clamp" || cell === "wasm_aot_clamp") {
        const mode = cell === "wasm_interp_empty" ? 0 : cell === "wasm_interp_native" ? 1 : 2;
        const initRc = rt._bench_init(ptr, pe.length, 1);
        check(initRc === 0, `bench_init failed at line ${initRc}`);
        const count = 65536;
        const isAot = cell === "wasm_aot_clamp";
        for (const phase of ["warmup", "sample"]) {
            const e0 = isAot ? (rt._bench_static_entries() >>> 0) : 0;
            const r0 = isAot ? (rt._bench_static_resumes() >>> 0) : 0;
            const t0 = process.hrtime.bigint();
            const rc = rt._bench_clamp_batch(mode, count);
            const dt = process.hrtime.bigint() - t0;
            check(rc === 0, `bench_clamp_batch(${phase}) failed at line ${rc}`);
            const rec = {
                calls: count,
                ticks: Number(dt),
                sum: Number(readSum(rt)),
            };
            if (isAot) {
                rec.compiled_entries = (rt._bench_static_entries() >>> 0) - e0;
                rec.compiled_resumes = (rt._bench_static_resumes() >>> 0) - r0;
            }
            out[phase] = rec;
        }
        check(rt._bench_close() === 0, "bench_close failed");
    } else if (cell === "wasm_aot_statics") {
        const initRc = rt._bench_init(ptr, pe.length, 2);
        check(initRc === 0, `bench_init(statics) failed at line ${initRc}`);
        const count = 16384;
        for (const [phase, startIdx] of [["warmup", 0], ["sample", count]]) {
            const e0 = rt._bench_static_entries() >>> 0;
            const r0 = rt._bench_static_resumes() >>> 0;
            const t0 = process.hrtime.bigint();
            const rc = rt._bench_statics_batch(count, startIdx);
            const dt = process.hrtime.bigint() - t0;
            check(rc === 0, `bench_statics_batch(${phase}) failed at line ${rc}`);
            out[phase] = {
                calls: count,
                ticks: Number(dt),
                sum: Number(readSum(rt)),
                compiled_entries: (rt._bench_static_entries() >>> 0) - e0,
                compiled_resumes: (rt._bench_static_resumes() >>> 0) - r0,
            };
        }
        check(rt._bench_close() === 0, "bench_close failed");
    } else {
        throw new Error(`unknown cell: ${cell}`);
    }

    rt.HEAPU8.fill(0, ptr, ptr + pe.length);
    rt._free(ptr);
    out.wasm_linear_memory_after_bytes = rt.HEAPU8.byteLength;
    out.node_rss_bytes = process.memoryUsage().rss;
    process.stdout.write(JSON.stringify(out) + "\n");
}

main().catch((err) => {
    console.error(err && err.stack ? err.stack : String(err));
    process.exit(1);
});
