"""Exercise constrained static slots across explicitly loaded application DLLs.

Use --native priority_plain for CTest. Optional --audit bcl_audit_host checks
the actual cross-image edges against IL emitted by SDK 10.0.403. --out NEW
preserves all inputs, and --replay EXISTING reuses those .NET 10.0.14 oracles.
"""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)
CONFIGS = ("release", "debug")
LIBS = ("Contract", "Twin")
METHODS = ("Ordinary", "Other", "Explicit", "Override", "Default", "First", "Second",
           "Third", "Fourth", "Base", "Replace", "Simple", "UnsignedOverride", "UnsignedBase",
           "Nested", "Transfers", "TwinOnly", "Combined", "RegularProduct", "SignedProduct", "UnsignedProduct",
           "MixedProduct", "SameProduct", "Products")
BAD = {
    "wrong-owner": ("Second", 3, "invalid imported static MethodImpl"),
    "wrong-signedness": ("Second", 3, "invalid imported static MethodImpl"),
    "duplicate": ("Second", 3, "duplicate imported static MethodImpl"),
    "wrong-prefix": ("Default", 3, "imported forwarding constraint mismatch"),
    "missing": ("Ordinary", 5, "unresolved constraint assembly"),
    "missing-twin": ("TwinOnly", 5, "unresolved constraint assembly"),
}


def run(folder, label, args, expected=0):
    status = subprocess.run(args, cwd=folder, timeout=180, capture_output=True,
                            encoding="utf-8", errors="replace")
    for extension, data in (("log", status.stdout), ("err", status.stderr)):
        (folder / f"{label}.{extension}").write_text(data, encoding="utf-8", newline="\n")
    if status.returncode != expected:
        raise RuntimeError(f"{folder}/{label} exit={status.returncode}\n{status.stdout}\n{status.stderr}")
    return status.stdout.splitlines(), status.stderr.splitlines()


def generate(root):
    dotnet = Path(shutil.which("dotnet") or "dotnet").resolve(strict=True)
    compiler = dotnet.parent / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    options = [dotnet, compiler, "-nologo", "-langversion:14", "-warnaserror+", "-nostdlib+",
               "-deterministic+", *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))]]
    runtime = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                  "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"}}}
    root.mkdir(parents=True)
    for config in CONFIGS:
        folder = root / config
        folder.mkdir()
        args = [*options, "-optimize+" if config == "release" else "-optimize-"]
        for lib in LIBS:
            run(folder, lib, [*args, "-target:library", f"-out:{lib}.dll", f"-define:{lib.upper()}",
                              HERE / "remote_contract.cs.in"])
        run(folder, "client-build", [*args, "-r:Contract.dll", "-r:Twin=Twin.dll", "-out:Client.dll",
                                     HERE / "remote_client.cs.in", HERE / "remote_copies.cs.in"])
        (folder / "Client.runtimeconfig.json").write_text(json.dumps(runtime), encoding="utf-8")
        # This entry reads intact files. .NET never executes the malformed copies.
        report, errors = run(folder, "metadata", [dotnet, "Client.dll", "copies"])
        copies = {row.split("\t")[1] for row in report if row.startswith("copy\t")}
        if errors or copies != {"changed", *[k for k in BAD if not k.startswith("missing")]}:
            raise ValueError(f"Unexpected metadata cases in {folder}")
        changed = folder / "changed"
        for file in ("Client.dll", "Client.runtimeconfig.json", "Twin.dll"):
            shutil.copyfile(folder / file, changed / file)
        for leaf in (folder, changed):
            rows, errors = run(leaf, "reference", [dotnet, "Client.dll"])
            if errors or len(rows) != len(METHODS):
                raise ValueError(f"Invalid Microsoft result in {leaf}")


def reference(folder):
    rows = {}
    values = {}
    for method, row in zip(METHODS, (folder / "reference.log").read_text().splitlines(), strict=True):
        owner, name, *results = row.split("\t")
        if owner != "Client" or name != method or len(results) != len(INPUTS) or any(
                not -(2**31) <= int(value) < 2**31 for value in results):
            raise ValueError(f"Invalid Microsoft row {row}")
        rows[name] = row
        values[name] = results
    if (values["Default"] != values["Ordinary"] or values["MixedProduct"] != values["RegularProduct"] or
            values["SignedProduct"] == values["UnsignedProduct"] or values["First"] == values["Third"] or
            values["Explicit"] == values["Override"] or values["Other"] == values["Ordinary"]):
        raise ValueError(f"Lost independent operator or overload controls in {folder}")
    return rows


def digest(folder, name):
    return hashlib.sha256((folder / f"{name}.dll").read_bytes()).hexdigest()


def command(host, folder, work, rows, methods, libraries):
    work.mkdir(exist_ok=True)

    def image(name):
        path = work / f"{name}.dll"
        return path if path.exists() else folder / path.name

    table = work / "expected.tsv"
    table.write_text("".join(rows[name] + "\n" for name in methods), encoding="utf-8", newline="\n")
    return [host, *[arg for name in libraries for arg in ("--load", image(name))], image("Client"), table]


def verify_audit(folder, work, manifest):
    definitions = {}
    names = {}
    client, contract, twin = (digest(folder, name) for name in ("Client", *LIBS))
    images = {client, contract, twin}
    for row in manifest:
        if row.startswith("il\t"):
            _, file, token, name, code = row.split("\t")
            identity = digest(folder, file[:-4]), token
            definitions[identity] = bytes.fromhex(code)
            names[identity] = name
    stack = []
    entered = Counter()
    for row in (work / "edges.tsv").read_text().splitlines():
        entry, source, caller, il, token, target, callee, method, event = row.split("\t")
        code = definitions[source, caller]
        offset = int(il.removeprefix("IL_"), 16)
        if (target not in images or not callee.startswith("06") or not token.startswith("0A") or
                (target != client and not method.endswith("::" + names[target, callee])) or
                code[offset:offset + 2] != b"\xfe\x16" or code[offset + 6] != 0x28 or
                int.from_bytes(code[offset + 7:offset + 11], "little") != int(token, 16)):
            raise ValueError(f"Audit did not preserve the original constrained MemberRef {row}")
        edge = entry, source, caller, il, token, target, callee, method
        if event == "enter":
            stack.append(edge)
            entered[entry, source, target, method] += 1
        elif event != "return" or not stack or stack.pop() != edge:
            raise ValueError(f"Unbalanced call {row}")
    required = (("Client::Default", client, contract, "Remote.IOp`1::op_CheckedAddition"),
                ("Client::Default", contract, client, "A::op_Addition"),
                ("Client::TwinOnly", client, twin, "Remote.IOp`1::Blend"),
                ("Client::MixedProduct", client, contract, "Remote.IProduct`3::Calculate"),
                ("Client::SameProduct", contract, client, "Factor::op_Multiply"))
    if stack or any(entered[key] != 5 for key in required) or any(
            key[0] in ("Client::Explicit", "Client::Override", "Client::Replace") for key in entered):
        raise ValueError(f"Incorrect default selection {entered}")
    return sum(entered.values())


def verify(root, native, audit):
    count = calls = rejected = edges = 0
    for config in CONFIGS:
        folder = root / config
        manifest = (folder / "metadata.log").read_text().splitlines()
        original = reference(folder)
        changed = reference(folder / "changed")
        differences = {name for name in METHODS if changed[name] != original[name]}
        if differences != {"Base", "Nested", "Combined"}:
            raise ValueError(f"Unexpected IL literal control results {differences}")
        count += len(METHODS) * len(INPUTS) * 2
        print(config, *(digest(folder, name) for name in ("Client", *LIBS)), flush=True)
        if not native:
            continue
        for label, leaf, rows, libs in (("direct", folder, original, LIBS),
                                         ("reverse", folder, original, LIBS[::-1]),
                                         ("altered", folder / "changed", changed, LIBS)):
            work = leaf / label
            args = command(native, leaf, work, rows, METHODS, libs)
            output, errors = run(work, "native", args)
            expected = [f"PASS Client::{name} 5" for name in METHODS]
            expected.append(f"NovaCLR priority methods={len(METHODS)} rows={len(METHODS) * 5} exceptions=0")
            if output != expected or errors:
                raise ValueError(f"Native mismatch {work}\n{output}\n{errors}")
            calls += len(METHODS) * len(INPUTS)
            if audit:
                traced = [audit, *args[1:], work / "raw.tsv", work / "edges.tsv"]
                if run(work, "audit", traced) != (expected, []):
                    raise ValueError(f"Audit mismatch {work}")
                edges += verify_audit(leaf, work, manifest)
        for name, (method, status, reason) in BAD.items():
            work = folder / name
            libs = {"missing": ("Twin",), "missing-twin": ("Contract",)}.get(name, LIBS)
            args = command(native, folder, work, original, (method, "Simple"), libs)
            output, errors = run(work, "invalid", args, expected=1)
            expected = ["PASS Client::Simple 5", "NovaCLR priority methods=2 rows=10 exceptions=0"]
            if output != expected or len(errors) != len(INPUTS) * 2:
                raise ValueError(f"Missing rejection or recovery {work}")
            values = original[method].split("\t")[2:]
            for i, (value, x) in enumerate(zip(values, INPUTS, strict=True)):
                mark = 2**31 - 1 if int(value) == -(2**31) else -(2**31)
                message = f"Client::{method} input={x} expected={value} actual={mark} status={status}"
                if (errors[i * 2] != message or reason not in errors[i * 2 + 1] or
                        "IL_" not in errors[i * 2 + 1] or "[Client.dll!" not in errors[i * 2 + 1]):
                    raise ValueError(f"Unexpected negative evidence {work}\n{errors}")
            rejected += len(INPUTS)
    print(f"Microsoft={count} NovaCLR={calls} audit={calls if audit else 0} "
          f"edges={edges} rejections={rejected} recoveries={rejected}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--out", type=Path)
    mode.add_argument("--replay", type=Path)
    parser.add_argument("--native", type=Path)
    parser.add_argument("--audit", type=Path)
    args = parser.parse_args()
    native = args.native.resolve(strict=True) if args.native else None
    audit = args.audit.resolve(strict=True) if args.audit else None
    if audit and not native:
        parser.error("--audit requires --native")
    if args.out or args.replay:
        root = (args.out or args.replay).resolve()
        if args.out:
            generate(root)
        verify(root, native, audit)
    elif native:
        with tempfile.TemporaryDirectory(prefix="NovaCLR-remote-static-") as directory:
            root = Path(directory) / "inputs"
            generate(root)
            verify(root, native, audit)
    else:
        parser.error("provide --native PROBE or choose --out or --replay")
