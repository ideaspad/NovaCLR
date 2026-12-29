"""Check closed static interface overrides, diamond conflicts and reabstraction across DLLs."""
import argparse
from collections import Counter
import json
from pathlib import Path
import shutil
import tempfile

from inherited_operators import CORE, DOTNET, FACADE, INPUTS, run, sha


HERE = Path(__file__).resolve().parent
CONFIGS = ("regular", "conflict", "reabstract", "rebound")
METHODS = ("Left", "Forward", "Top", "Deep", "Fallback", "Priority", "Joint",
           "Alternate", "Argument", "Plain", "Lifted", "Together", "Local")
REJECT = {"owner": "invalid imported override body", "signature": "imported override signature mismatch",
          "duplicate": "duplicate imported override", "parent": "undeclared imported override parent"}


def generate(root):
    root.mkdir(parents=True)
    compiler = DOTNET.parent / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = DOTNET.parent / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    common = [DOTNET, compiler, "-nologo", "-langversion:14", "-warnaserror+", "-nostdlib+",
              "-deterministic+", "-optimize+", *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))]]
    contract = HERE / "derived_contract.cs.in"
    run(root, "root", [*common, "-target:library", "-out:Root.dll", "-define:ROOT", contract])
    for name in CONFIGS[:3]:
        folder = root / name
        folder.mkdir()
        shutil.copyfile(root / "Root.dll", folder / "Root.dll")
        run(folder, "branch", [*common, "-r:Root.dll", "-target:library", "-out:Branch.dll",
                               "-define:" + name.upper(), contract])
    run(root, "client", [*common, "-r:Root.dll", "-r:regular/Branch.dll", "-out:Client.dll",
                         HERE / "derived_client.cs.in", HERE / "derived_variants.cs.in"])
    runtime = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
               "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"}}}
    for name in CONFIGS:
        folder = root / name
        if name == "rebound":
            shutil.copyfile(root / "regular/Branch.dll", folder / "Branch.dll")
        shutil.copyfile(root / "Client.dll", folder / "Client.dll")
        (folder / "Client.runtimeconfig.json").write_text(json.dumps(runtime), encoding="utf-8")
        run(folder, "metadata", [DOTNET, "Client.dll", "copies" if name == "regular" else "metadata"])
        if name == "regular":
            for variant in ("rebound", *REJECT):
                (folder / variant).rename(root / variant)
        run(folder, "reference", [DOTNET, "Client.dll"])


def metadata(folder):
    methods = {}
    copies = set()
    for line in (folder / "metadata.log").read_text(encoding="utf-8").splitlines():
        fields = line.split("\t")
        if fields[0] == "copy":
            copies.add(fields[1])
            continue
        tag, image, token, name, body, result, last, flags = fields
        if tag != "il" or not token.startswith("06") or (image, token) in methods:
            raise ValueError(f"Invalid MethodDef {line}")
        methods[image, token] = name, bytes.fromhex(body), result, last, flags
    if copies != ({"rebound", *REJECT} if folder.name == "regular" else set()):
        raise ValueError(f"Unexpected variants {copies}")
    return methods


def reference(folder):
    rows = {}
    lines = (folder / "reference.log").read_text(encoding="utf-8").splitlines()
    for name, row in zip(METHODS, lines, strict=True):
        owner, method, *values = row.split("\t")
        if owner != "Client" or method != name or len(values) != len(INPUTS) or any(
                not -(2**31) <= int(v) < 2**31 for v in values):
            raise ValueError(f"Invalid .NET result {row}")
        rows[name] = row
    return rows


def controls(root, values, tables):
    for image, count in (("Client", 1), ("Root", 2), ("Branch", 3)):
        if len({sha(root / name / (image + ".dll")) for name in CONFIGS}) != count:
            raise ValueError(f"Unexpected {image} control")
    if tables["regular"] != tables["rebound"]:
        raise ValueError("Rebinding a MethodImpl must preserve every MethodDef and IL byte")
    for name, changes in (("conflict", {"Left", "Forward", "Argument", "Together"}),
                          ("reabstract", {"Top", "Deep", "Together"}),
                          ("rebound", {"Left", "Forward", "Alternate", "Argument", "Together"})):
        actual = {k for k in METHODS if values["regular"][k] != values[name][k]}
        if actual != changes:
            raise ValueError(f"Unexpected affected entry points for {name} {actual}")

    def results(config, method):
        return values[config][method].split("\t")[2:]

    for name, method, expected in (("conflict", "Left", "-7101"), ("conflict", "Forward", "-7102"),
                                   ("reabstract", "Top", "-7103"), ("reabstract", "Deep", "-7105")):
        if results(name, method) != [expected] * len(INPUTS):
            raise ValueError(f"Wrong reference dispatch exception {name} {method}")
    if (results("regular", "Plain") != results("regular", "Lifted") or
            results("regular", "Plain") == results("regular", "Left") or
            results("regular", "Argument")[0] != "-7107" or
            results("conflict", "Argument") != ["-7108"] * len(INPUTS) or
            results("regular", "Top")[-1] != "-7104" or results("regular", "Deep")[-1] != "-7106" or
            results("regular", "Left") != results("rebound", "Alternate") or
            results("regular", "Alternate") != results("rebound", "Left")):
        raise ValueError("Missing arithmetic, overflow or rebinding control")


SDK = "System.Private.CoreLib"
GROUP = ("Left", "Top", "Fallback", "Deep", "Forward", "Priority", "Joint", "Alternate", "Argument")


def route(method, config, n):
    if method in ("Plain", "Lifted"):
        direct = method == "Plain"
        path = [("Client", "Client", "Regular" if direct else "Through")]
        if not direct:
            path += [("Root", "Derived.IRoute", "Forward"),
                     (SDK, "System.Numerics.IMultiplyOperators", "op_CheckedMultiply")]
        path += [("Root", "Derived.IProduct", "op_Multiply"),
                 (SDK, "System.Numerics.ISubtractionOperators", "op_CheckedSubtraction")]
        return path, ("Client", "Product", "op_Subtraction"), None
    high = method in ("Top", "Deep")
    direct = method in ("Left", "Top", "Argument", "Alternate")
    failed = (high and config == "reabstract") or (
        config == "conflict" and method in ("Left", "Forward", "Argument"))
    if (direct and failed) or (method == "Argument" and n == 0):
        return [], None, None
    source = {"Argument": "Pending", "Alternate": "Other"}.get(method, "Direct" if direct else "Through")
    path = [("Client", "Client", source)]
    if not direct and not failed:
        path.append(("Root", "Derived.IRoute", "Forward"))
    if failed:
        return path, ("Root", "Derived.IRoute", "Forward"), "dispatch"
    if method in ("Priority", "Joint"):
        return path, ("Client", "Explicit", "op_CheckedMultiply"), None
    if method == "Fallback":
        op = "Multiply"
    else:
        alternate = not high and (method == "Alternate") != (config == "rebound")
        path.append(("Branch" if high else "Root", "Derived.ITop" if high else "Derived.ILeft",
                     "Alternate" if alternate else "op_CheckedMultiply"))
        op = "Addition" if high or alternate else "Subtraction"
    path.append((SDK, "System.Numerics.I" + op + "Operators", "op_Checked" + op))
    return path, ("Client", "Pair", "op_" + op), "overflow" if high and n == INPUTS[-1] else None


def verify_trace(folder, methods, config):
    images = {sha(CORE): SDK}
    for name in ("Client", "Root", "Branch"):
        images[sha(folder / (name + ".dll"))] = name
    if len(images) != 4:
        raise ValueError("Image identity collision")
    records = iter((folder / "edges.tsv").read_text().splitlines())
    counts = Counter()
    raw = Counter()

    def edge():
        row = next(records).split("\t")
        if len(row) != 9:
            raise ValueError(f"Bad edge {row}")
        counts[row[-1]] += 1
        return row

    def lookup(digest, token):
        image = images[digest]
        name, code, result, rhs, flags = methods[image, token]
        owner, method = name.split("::", 1)
        key = (image, owner.split("`", 1)[0], method.rsplit(".", 1)[-1])
        if not code or (key[1] in ("Derived.ILeft", "Derived.ITop", "Derived.IProduct") and flags != "0091"):
            raise ValueError(f"Expected a real default body {key}")
        return key, name, code, result, rhs

    def operand(entry, label, caller, code, pc):
        if code[pc:pc + 2] != b"\xfe\x16" or code[pc + 6] != 0x28:
            raise ValueError(f"Missing original constrained. call {label}")
        member = f"{int.from_bytes(code[pc + 7:pc + 11], 'little'):08X}"
        if not member.startswith("0A"):
            raise ValueError(f"Missing MemberRef {label}")
        raw[label, f"IL_{pc + 6:04X}", "28", member, entry, caller] += 1
        return member

    for method in METHODS:
        entry = "Client::" + method
        for n in INPUTS:
            for slot in GROUP if method == "Together" else () if method == "Local" else (method,):
                path, end, failure = route(slot, config, n)
                stack = []
                previous = None
                for index, source in enumerate(path):
                    row = edge()
                    actual, origin, caller, where, member, target, callee, label, event = row
                    key, name, il, _, _ = lookup(origin, caller)
                    dest, full, _, result, rhs = lookup(target, callee)
                    expected = path[index + 1] if index + 1 < len(path) else end
                    pc = int(where.removeprefix("IL_"), 16)
                    if (actual != entry or event != "enter" or source != key or dest != expected or
                            full != label or (previous and previous != (origin, caller)) or
                            operand(entry, name, caller, il, pc) != member):
                        raise ValueError(f"Unexpected override edge {row}")
                    if dest[0] == "Client":
                        closed = ("Delta", "UInt32") if slot in ("Top", "Deep", "Joint") else (
                            "Amount", "Delta" if slot == "Fallback" else "Int32")
                        if (result, rhs) != closed:
                            raise ValueError(f"Incorrect closed override {row}")
                    previous = target, callee
                    stack.append(row[:-1])
                if failure:
                    row = edge()
                    origin, caller = previous
                    _, name, il, _, _ = lookup(origin, caller)
                    pc = int(row[3].removeprefix("IL_"), 16)
                    if row != [entry, origin, caller, f"IL_{pc:04X}", "00000000", origin, caller, name, "throw"]:
                        raise ValueError(f"Wrong exception source {row}")
                    if failure == "dispatch":
                        operand(entry, name, caller, il, pc)
                    elif il[pc] != 0xd6:  # add.ovf
                        raise ValueError(f"Wrong checked arithmetic {row}")
                for frame in reversed(stack):
                    if edge() != [*frame, "unwind" if failure else "return"]:
                        raise ValueError(f"Wrong return or unwind {frame}")
    hosts = {item[0] for item in raw}
    observed = Counter(tuple(line.split("\t")) for line in (folder / "raw.tsv").read_text().splitlines()
                       if line.split("\t", 1)[0] in hosts and line.split("\t")[2] == "28")
    if next(records, None) is not None or observed != raw:
        raise ValueError(f"Unexpected edges or IL {folder} {observed - raw} {raw - observed}")
    return counts


def command(folder, contract, expected, reverse=False):
    libraries = [CORE, FACADE, contract / "Root.dll", folder / "Branch.dll"]
    if reverse:
        libraries.reverse()
    return [*[arg for lib in libraries for arg in ("--load", lib)], folder / "Client.dll", expected]


def verify(root, native, audit):
    rows = {name: reference(root / name) for name in CONFIGS}
    tables = {name: metadata(root / name) for name in CONFIGS}
    controls(root, rows, tables)
    print(f"Runtime {sha(CORE)} facade {sha(FACADE)}", flush=True)
    count = len(METHODS) * len(INPUTS)
    expected = [f"PASS Client::{method} 5" for method in METHODS]
    expected.append(f"NovaCLR priority methods={len(METHODS)} rows={count} exceptions=0")
    events = Counter()
    for index, name in enumerate(CONFIGS):
        folder = root / name
        print(name, *(sha(folder / (image + ".dll")) for image in ("Client", "Root", "Branch")), flush=True)
        if not native:
            continue
        args = command(folder, folder, folder / "reference.log", reverse=bool(index % 2))
        if run(folder, "native", [native, *args]) != (expected, []):
            raise ValueError(f"Incorrect native results {name}")
        if audit:
            if run(folder, "audit", [audit, *args, folder / "raw.tsv", folder / "edges.tsv"]) != (expected, []):
                raise ValueError(f"Incorrect audit results {name}")
            events += verify_trace(folder, tables[name], name)
    if not native:
        return

    regular = rows["regular"]
    for name, reason in REJECT.items():
        work = root / name
        expected = work / "expected.tsv"
        expected.write_text(regular["Left"] + "\n" + regular["Local"] + "\n", encoding="utf-8", newline="\n")
        args = command(root / "regular", work, expected)
        output, errors = run(work, "refused", [native, *args], expected=1)
        if output != ["PASS Client::Local 5", "NovaCLR priority methods=2 rows=10 exceptions=0"] or len(errors) != 10:
            raise ValueError(f"Incorrect post-failure control {name}")
        for i, (n, value) in enumerate(zip(INPUTS, regular["Left"].split("\t")[2:], strict=True)):
            sentinel = 2147483647 if value == "-2147483648" else -2147483648
            message = f"Client::Left input={n} expected={value} actual={sentinel} status=3"
            detail = errors[2 * i + 1]
            if (errors[2 * i] != message or "IL_0002: dispatch: " + reason not in detail or
                    "[Client.dll!Client.Direct]" not in detail):
                raise ValueError(f"Wrong rejection {name}\n{errors}")
    total = count * len(CONFIGS)
    rejected = len(REJECT) * len(INPUTS)
    print(f"Microsoft={total} NovaCLR={total} audit={total if audit else 0} events={dict(events)} "
          f"rejections={rejected} recoveries={rejected}")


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
        with tempfile.TemporaryDirectory(prefix="NovaCLR-derived-operators-") as temporary:
            root = Path(temporary) / "inputs"
            generate(root)
            verify(root, native, audit)
    else:
        parser.error("provide --native HOST or --out NEW or --replay EXISTING")
