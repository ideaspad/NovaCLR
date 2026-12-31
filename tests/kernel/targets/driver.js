// Shared by Node and an offline, isolated headless browser profile.
async function verify(factory, inputs) {
    const check = (ok, message) => {
        if (!ok) throw new Error(message);
    };
    const decode = data => Uint8Array.from(atob(data), c => c.charCodeAt(0));
    const kernel = new WebAssembly.Module(decode(inputs.kernel));
    let raw;
    const runtime = await factory({
        instantiateWasm(imports, ready) {
            const instance = new WebAssembly.Instance(kernel, imports);
            raw = instance.exports;
            ready(instance, kernel);
            return raw;
        }
    });
    // JavaScript wrappers can silently adapt the wrong arity. Bind only raw
    // Wasm functions. Linking must reject a non-unary entry without calling it.
    const caller = new WebAssembly.Module(decode(inputs.bridge));
    const bind = bridge => new WebAssembly.Instance(caller, {env: {bridge}}).exports.dispatch;
    let rejected = false;
    try {
        bind(raw.load_inputs);
    } catch (error) {
        if (!(error instanceof WebAssembly.LinkError)) throw error;
        rejected = true;
    }
    check(rejected, "wrong bridge signature accepted");
    const entries = inputs.backends.map(name => bind(raw[name.slice(1)]));
    const call = (name, ...args) => {
        const line = runtime[name](...args);
        check(line === 0, name + " failed at C line " + line);
    };
    const copy = (base64) => {
        const bytes = decode(base64);
        const ptr = runtime._malloc(bytes.length);
        check(ptr !== 0, "allocation failed");
        runtime.HEAPU8.set(bytes, ptr);
        return [ptr, bytes.length];
    };
    const destroy = ([ptr, length]) => {
        runtime.HEAPU8.fill(0, ptr, ptr + length);
        runtime._free(ptr);
    };
    for (const platform of ["x64", "x86"]) {
        const bad = copy(inputs[platform]);
        call("_reject_platform", ...bad);
        destroy(bad);
    }
    const loadInputs = () => {
        const cases = copy(inputs.cases);
        const probe = copy(inputs.probe);
        call("_load_inputs", ...cases, ...probe);
        destroy(cases);
        destroy(probe);
    };
    loadInputs();

    // Values follow the independent tests/kernel/scalar/Oracle.cs cases.
    const expected = [0, 4, 10, 0, 5, 6, -2147483648];
    const out = runtime._malloc(4 * expected.length);
    check(out !== 0, "output allocation failed");
    const oldView = runtime.HEAPU8;
    const initialBytes = oldView.length;
    const big = runtime._malloc(initialBytes);
    check(big && runtime.HEAPU8.length > initialBytes, "linear memory did not grow");
    check(oldView.buffer !== runtime.HEAPU8.buffer && oldView.length === 0, "stale view");
    runtime._free(big);
    for (const [i, name] of inputs.backends.entries()) {
        runtime.HEAPU8.fill(0x55, out, out + 4 * expected.length);
        const line = entries[i](out);
        check(line === 0, name + " failed at C line " + line);
        const actual = runtime.HEAP32.slice(out / 4, out / 4 + expected.length);
        check(expected.every((value, i) => value === actual[i]), name + " returned " + actual);
    }
    // TASK-055 R2: closed State<int> and State<uint> must be isolated,
    // and closing the catalog must retire both the values and method handles.
    const statics = bind(raw.run_statics);
    const observed = [];
    for (const count of [2, 1]) {
        loadInputs();
        const line = statics(out);
        check(line === 0, "Statics failed at C line " + line);
        observed.push(...runtime.HEAP32.slice(out / 4, out / 4 + count));
    }
    check(observed.join(",") === "112,324,112", "Statics returned " + observed);
    let compiled = "";
    if (inputs.staticPackage) {
        const starts = runtime._static_entries(), resumes = runtime._static_resumes();
        check(starts === 3 && resumes > 0, "missing compiled root or continuation");
        compiled = " static AOT entries " + starts + " resumes " + resumes;
    }
    runtime._free(out);
    const afterGrowth = runtime.HEAPU8.length;
    const negative = inputs.negativeFramework || [];
    for (const key of negative) {
        const control = copy(inputs.cases);
        const wrong = copy(inputs[key]);
        call("_reject_framework", ...wrong, ...control);
        destroy(wrong);
        destroy(control);
    }
    return "PASS wasm32 " + inputs.backends.join(",") + " " + expected.join(",")
        + " Statics " + observed.join(",") + " bytes " + initialBytes + " to " + afterGrowth
        + " foreign framework rejections " + negative.length + compiled;
}
