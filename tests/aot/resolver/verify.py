"""Verify local AOT, wide callbacks and the two-image bridge in an x64 MSVC developer shell.

python -B tests/aot/resolver/verify.py SOURCE_ROOT AOT_TOOLS_DIR NOVACLR_LIB FRESH_DIR
Requires the Release AOT compiler and bridge from the same build as novaclr.lib.
"""

import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys


HERE = Path(__file__).resolve().parent


def run(out, *args, capture=False, env=None):
    print(subprocess.list2cmdline(args), flush=True)
    return subprocess.run(args, cwd=out, check=True, timeout=600, env=env,
                          stdout=subprocess.PIPE if capture else None).stdout


def fixture(out):
    (out / "Remote").mkdir()
    (out / "Peer").mkdir()
    for name in ("Local.cs", "Local.csproj", "Remote/Remote.cs", "Remote/Remote.csproj", "Peer/Peer.csproj"):
        shutil.copyfile(HERE / name, out / name)
    (out / "NuGet.Config").write_text(
        "<configuration><packageSources><clear /></packageSources></configuration>", encoding="utf-8")
    env = os.environ.copy()
    env.pop("LIB", None)
    env.update(DOTNET_CLI_HOME=str(out), DOTNET_NOLOGO="1", DOTNET_CLI_TELEMETRY_OPTOUT="1")
    run(out, "dotnet", "--version", env=env)
    run(out, "dotnet", "build", "Local.csproj", "-c", "Release", "-m:1",
        "--disable-build-servers", "-p:NuGetAudit=false", "-p:Platform=AnyCPU", env=env)
    data = run(out, "dotnet", "--fx-version", "10.0.14", "bin/Release/net10.0/Local.dll",
               env=env, capture=True)
    (out / "oracle.txt").write_bytes(data)
    bridge = run(out, "dotnet", "--fx-version", "10.0.14", "bin/Release/net10.0/Local.dll",
                 "--wide-bridge", env=env, capture=True)
    (out / "bridge.txt").write_bytes(bridge)
    callbacks = run(out, "dotnet", "--fx-version", "10.0.14", "bin/Release/net10.0/Local.dll",
                    "--wide-callbacks", env=env, capture=True)
    (out / "callbacks.txt").write_bytes(callbacks)
    run(out, "dotnet", "build", "Peer/Peer.csproj", "-c", "Release", "-m:1",
        "--disable-build-servers", "-p:NuGetAudit=false", "-p:Platform=AnyCPU", env=env)
    local = out / "bin/Release/net10.0/Local.dll"
    peer = out / "Peer/bin/Release/net10.0/Peer.dll"
    if peer.read_bytes() == local.read_bytes() or (
            peer.with_name("Remote.dll").read_bytes() != local.with_name("Remote.dll").read_bytes()):
        raise ValueError("expected two independent callers and the same dependency")
    for flag, name in (("--wide-helpers", "helpers"), ("--dispatch", "dispatch")):
        reference = run(out, "dotnet", "--fx-version", "10.0.14", local, flag, env=env, capture=True)
        other = run(out, "dotnet", "--fx-version", "10.0.14", peer, flag, env=env, capture=True)
        if reference != other:
            raise ValueError("mismatched callers or reference outputs")
        (out / f"{name}.txt").write_bytes(reference)


def read_rows(oracle, rows, names, columns, helper_names=()):
    records = oracle.read_text(encoding="utf-8").splitlines()
    selected = []
    headers = [("token", name) for name in names] + [("helper", name) for name in helper_names]
    for (kind, name), record in zip(headers, records[:len(headers)], strict=True):
        tag, token, method = record.split()
        if tag != kind or method != name:
            raise ValueError("unexpected oracle method " + record)
        selected.append(token)
    data = records[len(headers):]
    if len(data) != 50 or any(len(row.split()) != columns for row in data):
        raise ValueError("expected 50 complete input rows")
    rows.write_text("\n".join(data) + "\n", encoding="utf-8")
    return selected


def wide_tokens(out):
    return read_rows(out / "helpers.txt", out / "helper-rows.txt",
                     ("WidePair", "RemoteUnsigned", "RemoteDivide", "RemoteFold", "RemoteSeed",
                      "RemoteCascade"), 8,
                     ("Multiply", "Multiply", "Divide", "Seed", "Shift", "Fold", "Reduce", "Bump"))


def emit_dispatch(out, compiler, target):
    methods = wide_tokens(out)
    extra = read_rows(out / "dispatch.txt", out / "extra-rows.txt", ("NoInput", "Triple"), 5)
    roots, helpers = methods[:6] + extra, methods[6:-1]
    primary = out / "bin/Release/net10.0/Local.dll"
    peer = out / "Peer/bin/Release/net10.0/Peer.dll"
    rows = []
    first = (out / "helper-rows.txt").read_text(encoding="utf-8").splitlines()
    second = (out / "extra-rows.txt").read_text(encoding="utf-8").splitlines()
    for left, right in zip(first, second, strict=True):
        a, b = left.split(), right.split()
        if a[:2] != b[:2]:
            raise ValueError("dispatch input mismatch")
        rows.append(" ".join(b[:3] + a[2:] + b[3:]))
    (out / "dispatch-rows.txt").write_text("\n".join(rows) + "\n", encoding="utf-8")
    prefix = ["--wide-bridge", primary.with_name("Remote.dll"), *roots, "--wide-helpers"]
    run(out, compiler, primary, f"dispatch-{target}.cpp", target, *prefix, *helpers)
    run(out, compiler, peer, f"peer-{target}.cpp", target, *prefix,
        helpers[0], helpers[2], helpers[4], helpers[5])


def reject(out, compiler, app, target, operands, expected=5):
    output = out / "rejected.cpp"
    output.write_bytes(b"untouched")
    command = [compiler, app, output, target, *operands]
    print(subprocess.list2cmdline(command), flush=True)
    failed = subprocess.run(command, cwd=out, timeout=600, check=False)
    if failed.returncode != expected or output.read_bytes() != b"untouched":
        raise ValueError("unexpected selection result or partial output")


def verify_native(root, tools, out, libraries):
    app = out / "bin/Release/net10.0/Local.dll"
    remote = app.with_name("Remote.dll")
    compiler = tools / "novaclr_aotc.exe"
    selected = read_rows(out / "oracle.txt", out / "rows.txt",
                         ("Top", "Clip", "Pulse", "WideInt", "WideChain", "WideUnsigned",
                          "WideFold", "WidePositive"), 12)
    bridge = read_rows(out / "bridge.txt", out / "bridge-rows.txt",
                       ("WidePair", "RemoteUnsigned", "RemoteDivide", "RemoteFold", "RemoteSeed"), 7)
    callbacks = read_rows(out / "callbacks.txt", out / "callback-rows.txt",
                          ("Tunnel", "Relay", "Ratio", "Bias", "Plain", "Visit", "Tail"), 3)
    tunnel, relay, ratio, bias, plain, visit, tail = callbacks
    flag = "--wide-callbacks"
    methods = wide_tokens(out)
    roots, helpers, bump = methods[:6], methods[6:-1], methods[-1]
    prefix = ["--wide-bridge", remote, *roots, "--wide-helpers"]
    run(out, compiler, app, "generated.cpp", "native", *selected)
    for target in ("native", "wasm32"):
        # A missing bridge, a mismatched dependency or one invalid root
        # must reject the entire request before opening the output file.
        for operands in (bridge, ["--wide-bridge", app, *bridge],
                         ["--wide-bridge", remote, *bridge, selected[-1]]):
            reject(out, compiler, app, target, operands)
        run(out, compiler, app, f"bridge-{target}.cpp", target, "--wide-bridge", remote, *bridge)
        # Plain is reachable only from I4. Pulse belongs to another graph.
        # Neither can be promoted via the wide callback set.
        for token in (plain, selected[2], tunnel, visit, tail):
            reject(out, compiler, app, target, [tunnel, flag, relay, token])
        reject(out, compiler, app, target, [tunnel, flag, relay, relay], 1)
        reject(out, compiler, app, target, [tunnel, flag], 2)
        reject(out, compiler, app, target, ["--wide-bridge", remote, *bridge, flag, relay], 2)
        run(out, compiler, app, f"callbacks-{target}.cpp", target, tunnel, plain, flag, ratio, bias, relay)
        reject(out, compiler, app, target, [*prefix, *helpers, bump])
        reject(out, compiler, app, target, ["--wide-bridge", remote, roots[0], "--wide-helpers", helpers[1]])
        reject(out, compiler, app, target, [*prefix, *helpers, helpers[0]], 1)
        reject(out, compiler, app, target, prefix, 2)
        reject(out, compiler, app, target, [tunnel, "--wide-helpers", helpers[0]], 2)
        run(out, compiler, app, f"all-{target}.cpp", target, *prefix, *helpers)
        run(out, compiler, app, f"some-{target}.cpp", target, *prefix,
            helpers[0], helpers[2], helpers[4], helpers[5])
        emit_dispatch(out, compiler, target)
    for name in ("bridge", "callbacks", "all", "some", "dispatch", "peer"):
        native = (out / f"{name}-native.cpp").read_text(encoding="utf-8")
        wasm = (out / f"{name}-wasm32.cpp").read_text(encoding="utf-8")
        if native == wasm or native.replace('"x64-windows", 64,', '"wasm32-emscripten", 32,') != wasm:
            raise ValueError(f"target-dependent {name} output outside platform tags")
    for host, generated, rows, mode in (("resolver", "generated.cpp", "rows.txt", ""),
                                        ("callbacks", "callbacks-native.cpp", "callback-rows.txt", ""),
                                        ("cross", "bridge-native.cpp", "bridge-rows.txt", ""),
                                        ("helpers", "all-native.cpp", "helper-rows.txt", "all"),
                                        ("helpers", "some-native.cpp", "helper-rows.txt", "some")):
        exe = f"{host}-{mode}.exe" if mode else f"{host}.exe"
        run(out, "cl.exe", "/nologo", "/std:c++17", "/EHsc", "/utf-8", "/MD", "/O2", "/W4", "/WX",
            "/DNDEBUG", "/bigobj", f"/I{root / 'src'}", f"/I{root / 'docs/contracts'}",
            HERE / f"{host}.cpp", generated, tools / "novaclr_aot_bridge.lib",
            *libraries, f"/Fe:{exe}")
        run(out, out / exe, app, remote, out / rows, *([mode] if mode else []))
    flags = ["cl.exe", "/nologo", "/std:c++17", "/EHsc", "/utf-8", "/MD", "/O2", "/W4", "/WX",
             "/DNDEBUG", "/bigobj", f"/I{root / 'src'}", f"/I{root / 'docs/contracts'}"]
    # Only the provider symbol has external linkage. Give the second TU
    # its own provider while keeping its generated entries unchanged.
    run(out, *flags, "/Dgenerated_mixed=peer_mixed", "/c", "peer-native.cpp", "/Fopeer.obj")
    run(out, *flags, HERE / "dispatch.cpp", "dispatch-native.cpp", "peer.obj",
        tools / "novaclr_aot_bridge.lib", *libraries, "/Fe:dispatch.exe")
    peer = out / "Peer/bin/Release/net10.0/Peer.dll"
    run(out, out / "dispatch.exe", app, peer, remote, out / "dispatch-rows.txt")
    for path in (app, remote, out / "oracle.txt", out / "generated.cpp", out / "bridge.txt",
                 peer, out / "dispatch.txt", out / "dispatch-native.cpp", out / "peer-native.cpp",
                 out / "callbacks.txt", out / "callbacks-native.cpp", out / "callbacks-wasm32.cpp",
                 out / "helpers.txt", out / "all-native.cpp", out / "all-wasm32.cpp",
                 out / "some-native.cpp", out / "some-wasm32.cpp",
                 out / "bridge-native.cpp", out / "bridge-wasm32.cpp"):
        print(hashlib.sha256(path.read_bytes()).hexdigest(), path, flush=True)


def main():
    if len(sys.argv) != 5:
        raise SystemExit(__doc__)
    root, tools, lib, out = (Path(arg).resolve() for arg in sys.argv[1:])
    out.mkdir(parents=True)
    os.environ.update(TEMP=str(out), TMP=str(out))
    fixture(out)
    verify_native(root, tools, out, [lib])


if __name__ == "__main__":
    main()
