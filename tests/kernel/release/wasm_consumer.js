// Shared Node + HeadlessChrome verifier for NovaCLR-wasm32-Release.zip.
async function verifyWasmSdk(factory, payload) {
    const check = (ok, message) => {
        if (!ok) throw new Error(message);
    };
    const decode = (b64) => Uint8Array.from(atob(b64), (c) => c.charCodeAt(0));
    const wasmBytes = decode(payload.wasm);
    const mod = new WebAssembly.Module(wasmBytes);
    const runtime = await factory({
        instantiateWasm(imports, ready) {
            const instance = new WebAssembly.Instance(mod, imports);
            ready(instance, mod);
            return instance.exports;
        },
    });
    const oldView = runtime.HEAPU8;
    const initialBytes = oldView.byteLength;
    const growPtr = runtime._malloc(initialBytes);
    check(growPtr !== 0 && runtime.HEAPU8.byteLength > initialBytes, "linear memory did not grow");
    check(oldView.buffer !== runtime.HEAPU8.buffer && oldView.byteLength === 0, "stale buffer view");
    runtime._free(growPtr);

    const cases = decode(payload.cases);
    const ptr = runtime._malloc(cases.length);
    check(ptr !== 0, "cases malloc failed");
    runtime.HEAPU8.set(cases, ptr);
    const rc = runtime._verify_wasm_sdk(ptr, cases.length);
    runtime.HEAPU8.fill(0, ptr, ptr + cases.length);
    runtime._free(ptr);
    check(rc === 0, "wasm_consumer.c failed at line " + rc);
    return "PASS wasm32-release-sdk R0-R9 Clamp=0,4,10 Statics=112,324 R7/R9=NCR_UNSUPPORTED";
}
