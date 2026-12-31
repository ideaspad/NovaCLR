"""Relink R0/R1/R3 and optional R6/R8/R9 objects against SDKs using MSVC x64.

From the repository root, with both Windows SDK archives under out/:
python -B tests/kernel/compat/relink.py --config Debug --r2 R2_SDK --r3 R3_SDK --out NEW_DIR

--prior OLD_DIR reuses verify.py's recorded R0.obj and R1.obj without compiling
either. Omit it to produce both from the archived headers and C11 clients.
--r3-include DIR tests only a proposed header against older libraries.
Add --r6 R6_SDK --cases KernelCases.dll to --r3 R3_SDK for all 20 links.
--r6-include DIR instead checks a candidate R6 header against R0 through R3.
Add --r8 R8_SDK and --r9 R9_SDK (or --r9-include DIR) to extend relinking
with frozen R8 and candidate R9 C11 objects and Wasm32 layout checks.
--wasm-bin DIR additionally checks layout with clang, wasm-ld and Node.
Add --wasm-sdk DIR (and optional --wasm-r8-sdk DIR, or --wasm-build) with
--wasm-bin to compile independent Wasm32 R0..R9 C11 objects, link them against
libnovaclr.a, and execute real prefix negotiation & runtime checks in Node.
"""
import argparse
import base64
import json
from pathlib import Path
import shutil
import subprocess
import sys
import zipfile

HERE = Path(__file__).resolve().parent
ROOT = Path.cwd()
LEGACY = ROOT / "tests/kernel/compat"
sys.path.insert(0, str(LEGACY))
from verify import audit, compile_client, digest, verify  # noqa: E402


def extract_sdk(package, folder, config):
    # Only consume the two known installation members. Never unpack executable
    # tooling or scripts from a previous release into the active source tree.
    with zipfile.ZipFile(package) as archive:
        for name in ("include/novaclr/api.h", "lib/novaclr.lib"):
            item = f"{config}/{name}"
            audit.require(archive.namelist().count(item) == 1, f"missing or duplicate {item}")
            destination = folder / name
            destination.parent.mkdir(parents=True)
            destination.write_bytes(archive.read(item))
    return folder


def old_clients(prior, config, sdks, work):
    if prior is None:
        prior = work / "baseline"
        verify(sdks["R0"], sdks["R1"], config, prior)
    record = json.loads((prior / "compat.json").read_text(encoding="utf-8"))
    audit.require(record["config"] == config, "prior build configuration mismatch")
    clients = {}
    for name in ("R0", "R1"):
        obj = prior / f"{name}.obj"
        expected = record["clients"][name]
        audit.require(digest(obj) == expected["object"], f"changed {name} object")
        audit.require(digest(prior / f"{name}.c") == expected["source"], f"changed {name} source")
        audit.require(digest(sdks[name] / "include/novaclr/api.h") == expected["header"],
                      f"{name} archived header does not match compilation record")
        for target in ("R0", "R1"):
            link = record["links"][f"{name}-on-{target}"]
            audit.require(link["object"] == expected["object"], f"{name} prior link mismatch")
        clients[name] = obj.resolve()
    return clients, record["clients"]


def wasm_layout(work, tools, include, client, expected):
    module = work / ("layout.wasm" if client == "R3" else f"layout-{client.lower()}.wasm")
    obj = work / f"layout-{client.lower()}.o"
    audit.run(work, tools / "clang.exe", "--target=wasm32-unknown-emscripten", "-std=c11",
              "-Wall", "-Wextra", "-Werror", "-ffreestanding", "-O2", "-I", include,
              "-c", f"{client}.c", "-o", obj)
    audit.run(work, tools / "wasm-ld.exe", "--no-entry", "--export=layout", obj,
              "-o", module)
    script = """const fs = require("node:fs");
const moduleBytes = fs.readFileSync(process.argv[1]);
const {layout} = new WebAssembly.Instance(new WebAssembly.Module(moduleBytes)).exports;
console.log(JSON.stringify(Array.from({length: Number(process.argv[2])}, (_, i) => layout(i))));"""
    sizes = json.loads(audit.run(work, "node", "-e", script, module, str(len(expected))))
    audit.require(sizes == expected, f"unexpected {client} wasm32 layout: {sizes}")
    print(f"{client} Wasm32 layout only:", sizes)
    return {"sizes": sizes, "module": digest(module)}


WASM_LINK_SOURCES = {
    "R0": r"""
#include <novaclr/api.h>
#include <stddef.h>
_Static_assert(sizeof(void *) == 4 && sizeof(NCR_Api) == 20, "Wasm32 R0 layout");
#define CHECK(x) do { if (!(x)) return __LINE__; } while (0)
int check_compat(uint32_t target_rev, const uint8_t *cases, uint32_t size) {
    (void)target_rev; (void)cases; (void)size;
    const NCR_Api sentinel = {0, 0, NULL, NULL, NULL};
    const NCR_Api *api = &sentinel;
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_Api), &api) == NCR_OK);
    CHECK(api && api != &sentinel && api->major == NCR_API_MAJOR && api->size >= sizeof(NCR_Api));
    NCR_Handle ctx = 0;
    CHECK(api->create(&ctx) == NCR_OK && ctx != 0);
    CHECK(api->close(ctx) == NCR_OK);
    CHECK(api->close(ctx) == NCR_STALE_HANDLE);
    return 0;
}
""",
    "R1": r"""
#include <novaclr/api.h>
#include <stddef.h>
_Static_assert(sizeof(void *) == 4 && sizeof(NCR_ApiR1) == 40, "Wasm32 R1 layout");
#define CHECK(x) do { if (!(x)) return __LINE__; } while (0)
#define TEXT(s) ((NCR_Bytes){(const uint8_t *)(s), sizeof(s) - 1})
int check_compat(uint32_t target_rev, const uint8_t *cases, uint32_t size) {
    (void)target_rev;
    const NCR_Api *base = NULL;
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR1), &base) == NCR_OK);
    CHECK(base && base->major == NCR_API_MAJOR && base->size >= sizeof(NCR_ApiR1));
    const NCR_ApiR1 *r1 = (const NCR_ApiR1 *)base;
    NCR_Handle ctx = 0, img = 0, method = 0;
    CHECK(base->create(&ctx) == NCR_OK && ctx != 0);
    CHECK(r1->load(ctx, (NCR_Bytes){cases, size}, &img) == NCR_OK && img != 0);
    CHECK(r1->seal(ctx) == NCR_OK);
    CHECK(r1->resolve(ctx, img, TEXT("Nova.Tests.KernelCases"), TEXT("Clamp"),
                      TEXT("i32(i32)"), &method) == NCR_OK && method != 0);
    const int32_t x = 11;
    int32_t out = 0;
    CHECK(r1->invoke_i32(ctx, method, &x, 1, &out) == NCR_OK && out == 10);
    CHECK(base->close(ctx) == NCR_OK);
    return 0;
}
""",
    "R3": r"""
#include <novaclr/api.h>
#include <stddef.h>
_Static_assert(sizeof(void *) == 4 && sizeof(NCR_ApiR3) == 44, "Wasm32 R3 layout");
#define CHECK(x) do { if (!(x)) return __LINE__; } while (0)
int check_compat(uint32_t target_rev, const uint8_t *cases, uint32_t size) {
    (void)target_rev;
    const NCR_Api *base = NULL;
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR3), &base) == NCR_OK);
    CHECK(base && base->major == NCR_API_MAJOR && base->size >= sizeof(NCR_ApiR3));
    const NCR_ApiR3 *r3 = (const NCR_ApiR3 *)base;
    NCR_Handle ctx = 0, img = UINT64_MAX;
    CHECK(base->create(&ctx) == NCR_OK && ctx != 0);
    CHECK(r3->load_framework(ctx, (NCR_Bytes){NULL, 0}, &img) == NCR_BAD_ARGUMENT);
    CHECK(img == UINT64_MAX);
    CHECK(r3->load_framework(ctx, (NCR_Bytes){cases, size}, &img) == NCR_UNSUPPORTED);
    CHECK(img == UINT64_MAX);
    CHECK(base->close(ctx) == NCR_OK);
    return 0;
}
""",
    "R6": r"""
#include <novaclr/api.h>
#include <stddef.h>
_Static_assert(sizeof(void *) == 4 && sizeof(NCR_ApiR6) == 48, "Wasm32 R6 layout");
#define CHECK(x) do { if (!(x)) return __LINE__; } while (0)
int check_compat(uint32_t target_rev, const uint8_t *cases, uint32_t size) {
    (void)target_rev;
    const NCR_Api *base = NULL;
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR6), &base) == NCR_OK);
    CHECK(base && base->major == NCR_API_MAJOR && base->size >= sizeof(NCR_ApiR6));
    const NCR_ApiR6 *r6 = (const NCR_ApiR6 *)base;
    const NCR_ApiR1 *r1 = &r6->base.base;
    NCR_Handle ctx = 0, img = 0;
    CHECK(base->create(&ctx) == NCR_OK && ctx != 0);
    CHECK(r6->seal_static(ctx, 0) == NCR_BAD_ARGUMENT);
    CHECK(r6->seal_static(ctx, UINT32_MAX) == NCR_WRONG_STATE);
    CHECK(r1->load(ctx, (NCR_Bytes){cases, size}, &img) == NCR_OK && img != 0);
    CHECK(r6->seal_static(ctx, UINT32_MAX) == NCR_UNSUPPORTED);
    CHECK(r1->seal(ctx) == NCR_OK);
    CHECK(r6->seal_static(ctx, UINT32_MAX) == NCR_WRONG_STATE);
    CHECK(base->close(ctx) == NCR_OK);
    CHECK(r6->seal_static(ctx, UINT32_MAX) == NCR_STALE_HANDLE);
    return 0;
}
""",
    "R8": r"""
#include <novaclr/api.h>
#include <stddef.h>
_Static_assert(sizeof(void *) == 4 && sizeof(NCR_ApiR8) == 76, "Wasm32 R8 layout");
#define CHECK(x) do { if (!(x)) return __LINE__; } while (0)
#define TEXT(s) ((NCR_Bytes){(const uint8_t *)(s), sizeof(s) - 1})
int check_compat(uint32_t target_rev, const uint8_t *cases, uint32_t size) {
    const NCR_Api sentinel = {0, 0, NULL, NULL, NULL};
    const NCR_Api *base = &sentinel;
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR8), &base) == NCR_OK);
    CHECK(base && base != &sentinel && base->major == NCR_API_MAJOR && base->size >= sizeof(NCR_ApiR8));
    if (target_rev == 8u) CHECK(base->size == sizeof(NCR_ApiR8));
    const NCR_Api *extra = &sentinel;
    CHECK(ncr_query(NCR_API_MAJOR, base->size + 1, &extra) == NCR_VERSION_MISMATCH && extra == &sentinel);
    const NCR_ApiR8 *r8 = (const NCR_ApiR8 *)base;
    const NCR_ApiR1 *r1 = &r8->base.base.base.base;
    CHECK(r8->resolve_values && r8->invoke_values && r8->release_ref);
    NCR_Handle ctx = 0, img = 0, method = UINT64_MAX;
    CHECK(base->create(&ctx) == NCR_OK && ctx != 0);
    CHECK(r8->release_ref(ctx, 0) == NCR_WRONG_STATE);
    CHECK(r1->load(ctx, (NCR_Bytes){cases, size}, &img) == NCR_OK && img != 0);
    CHECK(r1->seal(ctx) == NCR_OK);
    CHECK(r8->resolve_values(ctx, img, TEXT("Nova.Tests.KernelCases"), TEXT("Clamp"),
                             TEXT("i32(i32)"), &method) == NCR_UNSUPPORTED && method == UINT64_MAX);
    CHECK(base->close(ctx) == NCR_OK);
    CHECK(r8->release_ref(ctx, 1) == NCR_STALE_HANDLE);
    return 0;
}
""",
    "R9": r"""
#include <novaclr/api.h>
#include <stddef.h>
_Static_assert(sizeof(void *) == 4 && sizeof(NCR_ApiR9) == 80, "Wasm32 R9 layout");
#define CHECK(x) do { if (!(x)) return __LINE__; } while (0)
#define TEXT(s) ((NCR_Bytes){(const uint8_t *)(s), sizeof(s) - 1})
int check_compat(uint32_t target_rev, const uint8_t *cases, uint32_t size) {
    const NCR_Api sentinel = {0, 0, NULL, NULL, NULL};
    const NCR_Api *base = &sentinel;
    const NCR_Status st = ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR9), &base);
    if (target_rev < 9u) {
        CHECK(st == NCR_VERSION_MISMATCH && base == &sentinel);
        CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR8), &base) == NCR_OK);
        CHECK(base && base->size == sizeof(NCR_ApiR8) && base->major == NCR_API_MAJOR);
        return 0;
    }
    CHECK(st == NCR_OK && base && base != &sentinel && base->size == sizeof(NCR_ApiR9));
    const NCR_Api *extra = &sentinel;
    CHECK(ncr_query(NCR_API_MAJOR, base->size + 1, &extra) == NCR_VERSION_MISMATCH && extra == &sentinel);
    const NCR_ApiR9 *r9 = (const NCR_ApiR9 *)base;
    const NCR_ApiR1 *r1 = &r9->base.base.base.base.base;
    CHECK(r9->seal_profile != NULL);
    NCR_Handle ctx = 0, img = 0, method = 0;
    CHECK(base->create(&ctx) == NCR_OK && ctx != 0);
    const NCR_Profile c1 = {NCR_PROFILE_VERSION, sizeof(NCR_Profile), NCR_CAP_RUNTIME_LIFETIME, 0, 0, 0, 0};
    CHECK(r9->seal_profile(ctx, &c1, NULL) == NCR_WRONG_STATE);
    CHECK(r1->load(ctx, (NCR_Bytes){cases, size}, &img) == NCR_OK && img != 0);
    CHECK(r9->seal_profile(ctx, &c1, NULL) == NCR_UNSUPPORTED);
    CHECK(r1->seal(ctx) == NCR_OK);
    CHECK(r9->seal_profile(ctx, &c1, NULL) == NCR_WRONG_STATE);
    CHECK(r1->resolve(ctx, img, TEXT("Nova.Tests.KernelCases"), TEXT("Clamp"),
                      TEXT("i32(i32)"), &method) == NCR_OK && method != 0);
    const int32_t x = 11;
    int32_t out = 0;
    CHECK(r1->invoke_i32(ctx, method, &x, 1, &out) == NCR_OK && out == 10);
    CHECK(base->close(ctx) == NCR_OK);
    CHECK(r9->seal_profile(ctx, &c1, NULL) == NCR_STALE_HANDLE);
    return 0;
}
""",
}


def discover_wasm_packs(tools, explicit_packs, pack_version):
    if explicit_packs is not None:
        return explicit_packs.resolve(strict=True), pack_version
    # tools is typically <packs>/Microsoft.NET.Runtime.Emscripten.3.1.56.Sdk.win-x64/<ver>/tools/bin
    if len(tools.parents) >= 4:
        ver_dir = tools.parents[1]
        sdk_dir = tools.parents[2]
        packs_dir = tools.parents[3]
        if sdk_dir.name == "Microsoft.NET.Runtime.Emscripten.3.1.56.Sdk.win-x64":
            return packs_dir, ver_dir.name
    raise ValueError("Supply --wasm-packs when --wasm-bin is outside dotnet/packs")


def wasm_relink_suite(work, tools, options, header_includes, cases_path):
    sys.path.insert(0, str(ROOT / "tests/kernel/targets"))
    from verify_wasm import configure, executable

    wasm_dir = work / "wasm-relink"
    wasm_dir.mkdir()
    packs_dir, pack_ver = discover_wasm_packs(tools, options.wasm_packs, options.wasm_pack_version)
    node = executable("node")
    env, em, python = configure(packs_dir, pack_ver, node, wasm_dir)

    def run_em(label, *args):
        log = wasm_dir / f"{label}.log"
        with log.open("wb") as stream:
            res = subprocess.run(args, cwd=wasm_dir, env=env, stdout=stream,
                                 stderr=subprocess.STDOUT, timeout=240, check=False)
        text = log.read_text(encoding="utf-8", errors="replace").strip()
        if res.returncode:
            raise RuntimeError(f"wasm relink {label} failed ({res.returncode}):\n{text[-1500:]}")
        return text

    wasm_sdks = {}
    if options.wasm_r8_sdk:
        wasm_sdks["R8"] = (8, options.wasm_r8_sdk.resolve(strict=True))
    if options.wasm_sdk:
        target_name = "R9" if "R9" in header_includes else ("R8" if "R8" in header_includes else "R6")
        target_num = int(target_name[1:])
        wasm_sdks[target_name] = (target_num, options.wasm_sdk.resolve(strict=True))
    elif options.wasm_build:
        stage = wasm_dir / "stage"
        run_em("configure", "cmake", "-S", ROOT, "-B", wasm_dir / "build", "-G", "Ninja",
               f"-DCMAKE_TOOLCHAIN_FILE={em / 'cmake/Modules/Platform/Emscripten.cmake'}",
               "-DBUILD_TESTING=OFF", "-DCMAKE_BUILD_TYPE=Release",
               f"-DCMAKE_INSTALL_PREFIX={stage}")
        run_em("build", "cmake", "--build", wasm_dir / "build", "--target", "install", "--parallel", "3")
        target_name = "R9" if "R9" in header_includes else "R8"
        wasm_sdks[target_name] = (int(target_name[1:]), stage)

    wasm_clients = {}
    client_records = {}
    for rev in ("R0", "R1", "R3", "R6", "R8", "R9"):
        if rev not in header_includes or rev not in WASM_LINK_SOURCES:
            continue
        inc = header_includes[rev]
        src = wasm_dir / f"wasm-{rev}.c"
        obj = wasm_dir / f"wasm-{rev}.o"
        src.write_text(WASM_LINK_SOURCES[rev].lstrip("\n"), encoding="utf-8")
        run_em(f"compile-{rev}", python, "-B", em / "emcc.py", "-std=c11", "-O1",
               "-Wall", "-Wextra", "-Werror", "-I", inc, "-c", src, "-o", obj)
        wasm_clients[rev] = obj
        client_records[rev] = {
            "source": digest(src),
            "object": digest(obj),
            "header": digest(inc / "novaclr/api.h"),
        }

    cases_b64 = base64.b64encode(cases_path.read_bytes()).decode("ascii")
    links = {}
    for target_name, (target_rev, sdk_path) in wasm_sdks.items():
        archive = sdk_path / "lib/libnovaclr.a"
        audit.require(archive.is_file(), f"missing Wasm32 archive {archive}")
        lib_sha = digest(archive)
        for rev, obj in wasm_clients.items():
            pair = f"{rev}-on-wasm-{target_name}"
            expected_obj = client_records[rev]["object"]
            audit.require(digest(obj) == expected_obj, f"{pair} object changed before link")
            js = wasm_dir / f"{pair}.js"
            wasm_file = wasm_dir / f"{pair}.wasm"
            run_em(f"link-{pair}", python, "-B", em / "em++.py", "-O1", "-fwasm-exceptions",
                   "--no-entry", "-sMODULARIZE=1", "-sEXPORT_NAME=createCompat",
                   "-sALLOW_MEMORY_GROWTH=1",
                   "-sEXPORTED_FUNCTIONS=_check_compat,_malloc,_free",
                   obj, archive, "-o", js)
            audit.require(digest(obj) == expected_obj and digest(archive) == lib_sha,
                          f"{pair} input changed during link")
            wasm_b64 = base64.b64encode(wasm_file.read_bytes()).decode("ascii")
            cjs = wasm_dir / f"{pair}.cjs"
            cjs.write_text(
                "const b64 = s => Uint8Array.from(atob(s), c => c.charCodeAt(0));\n"
                f"require('./{js.name}')({{wasmBinary: b64('{wasm_b64}')}}).then(m => {{\n"
                f"  const img = b64('{cases_b64}');\n"
                "  const p = m._malloc(img.length);\n"
                "  if (!p) throw new Error('malloc failed');\n"
                "  try {\n"
                "    m.HEAPU8.set(img, p);\n"
                f"    const rc = m._check_compat({target_rev}, p, img.length);\n"
                f"    if (rc) throw new Error('{pair} failed at C line ' + rc);\n"
                f"    console.log('PASS {pair}');\n"
                "  } finally { m._free(p); }\n"
                "}).catch(e => { console.error(e); process.exitCode = 1; });\n",
                encoding="utf-8")
            result = run_em(f"node-{pair}", node, cjs)
            audit.require(result == f"PASS {pair}", f"unexpected Wasm32 link output: {result}")
            print(f"Wasm32 {pair}: {result}")
            links[pair] = {
                "object": expected_obj,
                "archive": lib_sha,
                "wasm": digest(wasm_file),
                "result": result,
            }
    return client_records, links


def run(options):
    work = options.out.resolve()
    work.mkdir(parents=True)
    config = options.config
    sdks = {}
    packages = {}
    for name, path in (("R0", options.r0_zip), ("R1", options.r1_zip)):
        packages[name] = digest(path)
        sdks[name] = extract_sdk(path, work / f"SDK-{name}", config)
    sdks["R2"] = options.r2.resolve(strict=True)
    if options.r3:
        sdks["R3"] = options.r3.resolve(strict=True)
        includes = {"R3": sdks["R3"] / "include"}
    else:
        includes = {"R3": options.r3_include.resolve(strict=True)}
    if options.r6:
        sdks["R6"] = options.r6.resolve(strict=True)
        includes["R6"] = sdks["R6"] / "include"
    elif options.r6_include:
        includes["R6"] = options.r6_include.resolve(strict=True)
    if options.r8:
        sdks["R8"] = options.r8.resolve(strict=True)
        includes["R8"] = sdks["R8"] / "include"
    if options.r9:
        sdks["R9"] = options.r9.resolve(strict=True)
        includes["R9"] = sdks["R9"] / "include"
    elif options.r9_include:
        includes["R9"] = options.r9_include.resolve(strict=True)
    if options.cases:
        cases = work / "KernelCases.dll"
        shutil.copyfile(options.cases, cases)
        packages[cases.name] = digest(cases)
        audit.require(packages[cases.name] == "8d3b4d87a0b0453bf96a4be896d2e06485eb28954aee5f1538c9aaebd1c148d3",
                      "use KernelCases.dll from tests/kernel/reference/verify.ps1")

    clients, records = old_clients(options.prior, config, sdks, work)
    crt = "/MDd" if config == "Debug" else "/MD"
    consumer_map = {
        "R3": LEGACY / "r3_consumer.c",
        "R6": HERE / "r6_consumer.c",
        "R8": HERE / "r8_consumer.c",
        "R9": HERE / "r9_consumer.c",
    }
    for name, include in includes.items():
        source = work / f"{name}.c"
        shutil.copyfile(consumer_map[name], source)
        audit.require(include.name.lower() == "include", "supply the public include directory")
        clients[name] = compile_client(work, source, include.parent, crt)
        records[name] = {"source": digest(source), "object": digest(clients[name]),
                         "header": digest(include / "novaclr/api.h")}
    evidence = {"config": config, "packages": packages, "clients": records, "links": {}}
    if options.wasm_bin:
        tools = options.wasm_bin.resolve(strict=True)
        evidence["wasm32_layout_only"] = wasm_layout(work, tools, includes["R3"], "R3", [20, 40, 44, 8, 80])
        if "R6" in includes:
            evidence["wasm32_r6_layout_only"] = wasm_layout(
                work, tools, includes["R6"], "R6", [20, 40, 44, 48, 8, 80])
        if "R8" in includes:
            evidence["wasm32_r8_layout_only"] = wasm_layout(
                work, tools, includes["R8"], "R8", [20, 40, 44, 48, 64, 76, 16, 24])
        if "R9" in includes:
            evidence["wasm32_r9_layout_only"] = wasm_layout(
                work, tools, includes["R9"], "R9", [20, 40, 44, 48, 64, 76, 80, 32, 96, 28, 52])
        if options.wasm_sdk or options.wasm_r8_sdk or options.wasm_build:
            audit.require(options.cases is not None,
                          "Wasm32 relink execution requires --cases KernelCases.dll")
            all_includes = {"R0": sdks["R0"] / "include", "R1": sdks["R1"] / "include", **includes}
            wasm_clients, wasm_links = wasm_relink_suite(
                work, tools, options, all_includes, work / "KernelCases.dll")
            evidence["wasm32_clients"] = wasm_clients
            evidence["wasm32_links"] = wasm_links

    for target, sdk in sdks.items():
        archive = sdk / "lib/novaclr.lib"
        library_digest = digest(archive)
        for name, obj in clients.items():
            pair = f"{name}-on-{target}"
            exe = work / f"{pair}.exe"
            expected = records[name]["object"]
            audit.require(digest(obj) == expected, f"{pair} object changed before link")
            libraries = [archive, "bcrypt.lib"] if target in ("R3", "R6", "R8", "R9") else [archive]
            audit.run(work, "link", "/nologo", "/machine:x64", f"/out:{exe}", obj, *libraries)
            audit.require(digest(obj) == expected and digest(archive) == library_digest,
                          f"{pair} input changed during link")
            args = []
            if name == "R1":
                args = ["R0" if target == "R0" else "R1"]
            elif name == "R3":
                args = ["R3" if target in ("R6", "R8", "R9") else target]
            elif name == "R6":
                args = ["R6" if target in ("R8", "R9") else target]
            elif name in ("R8", "R9"):
                args = [target]
            result = audit.run(work, exe, *args).strip()
            print(f"{pair}: {result}")
            evidence["links"][pair] = {"object": expected, "archive": library_digest,
                                       "executable": digest(exe), "args": args, "result": result}
    (work / "relink.json").write_text(json.dumps(evidence, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--config", choices=("Debug", "Release"), required=True)
    parser.add_argument("--r0-zip", type=Path, default=ROOT / "out/NovaCLR-R0-win-x64-msvc.zip")
    parser.add_argument("--r1-zip", type=Path, default=ROOT / "out/NovaCLR-R1-win-x64-msvc.zip")
    parser.add_argument("--prior", type=Path)
    parser.add_argument("--r2", type=Path, required=True)
    candidate = parser.add_mutually_exclusive_group(required=True)
    candidate.add_argument("--r3", type=Path)
    candidate.add_argument("--r3-include", type=Path)
    extension = parser.add_mutually_exclusive_group()
    extension.add_argument("--r6", type=Path)
    extension.add_argument("--r6-include", type=Path)
    parser.add_argument("--r8", type=Path)
    r9_group = parser.add_mutually_exclusive_group()
    r9_group.add_argument("--r9", type=Path)
    r9_group.add_argument("--r9-include", type=Path)
    parser.add_argument("--cases", type=Path)
    parser.add_argument("--wasm-bin", type=Path)
    parser.add_argument("--wasm-sdk", type=Path)
    parser.add_argument("--wasm-r8-sdk", type=Path)
    parser.add_argument("--wasm-build", action="store_true")
    parser.add_argument("--wasm-packs", type=Path)
    parser.add_argument("--wasm-pack-version", default="10.0.16")
    parser.add_argument("--out", type=Path, required=True)
    options = parser.parse_args()
    if (options.wasm_sdk or options.wasm_r8_sdk or options.wasm_build) and not options.wasm_bin:
        parser.error("Wasm32 relink options require --wasm-bin")
    if (options.r6 or options.r6_include) and not options.r3:
        parser.error("R6 verification requires the earlier --r3 SDK")
    if (options.r8 or options.r9 or options.r9_include) and not options.r3:
        parser.error("R8/R9 verification requires the earlier --r3 SDK")
    if bool(options.cases) != bool(options.r6 or options.r9 or options.wasm_sdk or
                                   options.wasm_r8_sdk or options.wasm_build):
        parser.error("use --cases with --r6, --r9, or Wasm32 relink")
    run(options)
