"""Check String.Substring/Remove IL, exception state and checked construction.

python -B tests/compat/bcl_audit/string_slices.py --hosts HOSTS --out NEW
Uses the Windows x64 SDK and CoreLib pinned by the other BCL audits. A nonzero
exit preserves the first mismatch and all files already emitted to NEW.
"""
import argparse
from collections import Counter
import json
from pathlib import Path
import shutil
import subprocess
import sys

from decimal_cases import CORE, IMAGES, digest
from migration import ROOT, require
from string_char_edges import invoke, patch
from sum_il import PATCH, SDK, check_files

sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))
from joint_pe import Image
sys.path.pop(0)


ROOTS = {
    "06000A43": ("Substring", "20010e08", 30, 5),
    "06000A44": ("Substring", "20020e0808", 35, 15),
    "06000A20": ("Remove", "20010e08", 15, 5),
    "06000A1F": ("Remove", "20020e0808", 40, 15),
}
MANAGED = {
    "06000A46": ("System.String::InternalSubString", 29),
    "06000966": ("System.String::FastAllocateString", 40),
    "0600036B": ("System.Buffer::Memmove", 51),
    "06001EAB": ("System.SpanHelpers::Memmove", 51),
    "06000A45": ("System.String::ThrowSubstringArgumentOutOfRange", 20),
    "06000CB1": ("System.ArgumentOutOfRangeException::ThrowIfNegative", 104),
    "06000CB5": ("System.ArgumentOutOfRangeException::ThrowIfGreaterThan", 32),
    "060016BB": ("System.Int32::IsNegative", 104),
    "0600165A": ("System.Int32::CompareTo", 32),
}


def prepare(dotnet, source, out):
    compiler = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    caller = out / "StringSlices.dll"
    cfg = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                              "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}
    caller.with_suffix(".runtimeconfig.json").write_text(json.dumps(cfg), encoding="ascii")
    shutil.copyfile(source, out / "StringSlices.cs")
    subprocess.run([dotnet, compiler, "-nologo", "-nostdlib+", "-langversion:14", "-noconfig", "-optimize+",
                    "-warnaserror+", "-deterministic+", "-out:" + caller.name,
                    *["-r:" + str(ref) for ref in sorted(refs.glob("*.dll"))], "StringSlices.cs"],
                   cwd=out, check=True, timeout=150)
    oracle = out / "oracle.tsv"
    with oracle.open("xb") as output:
        subprocess.run([dotnet, caller], cwd=out, stdout=output, check=True, timeout=90)
    rows = [row.split("\t") for row in oracle.read_text(encoding="ascii").splitlines()]
    require(len(rows) == 12 and all(len(row) == 7 and row[0] == "Entry" for row in rows), "oracle row count")
    for _, method, *answers in rows:
        if method in ("Details", "RemoveDetails"):
            require(not {"-1", "-2"}.intersection(answers), "reference exception mismatch")
        if method in ("Carry", "Null"):
            require(answers == ["1"] * 5, "reference bounds or null mismatch")
    return caller, oracle


def check_trace(app, core, files):
    dispatch, events = [[line.split("\t") for line in path.read_text(encoding="utf-8").splitlines()]
                        for path in files]
    require(not any(row[2] in ("10012", "10030") for row in dispatch), "legacy string slice dispatch")
    roots, nested = Counter(), Counter()
    stack = []
    for entry, source, caller, label, member, destination, token, symbol, event in events:
        if source != CORE and token not in ROOTS:
            continue
        if source == CORE and not stack:
            continue  # independent get_Chars and get_Length in the test hash
        require(source in (app.sha, CORE) and destination == CORE, "unexpected image identity")
        owner = app if source == app.sha else core
        _, ref = owner.site(caller, label, member)
        method = core.method(token)
        require(symbol == method.full_name and event in ("enter", "return", "unwind", "service"), symbol)
        key = (entry, source, caller, label, member, token)
        if source == app.sha:
            name, signature, _, _ = ROOTS[token]
            require(ref == (name, signature, "") and symbol == "System.String::" + name and
                    method.signature.hex() == signature and entry != "Entry::Null", "wrong root")
            roots[token, event] += 1
        else:
            if event in ("enter", "service"):
                require(stack and stack[-1][-1] == caller, "incorrect managed parent " + symbol)
            nested[token, event] += 1
        if event == "enter":
            require(method.ordinary_il(), "non-IL target " + symbol)
            stack.append(key)
        elif event != "service":
            require(stack and stack.pop() == key, "mismatched managed exit")
    require(not stack, "unterminated managed call")
    for token, (_, _, calls, failures) in ROOTS.items():
        require((roots[token, "enter"], roots[token, "return"], roots[token, "unwind"]) ==
                (calls, calls - failures, failures), "root trace " + token)
    for token, (symbol, count) in MANAGED.items():
        require(core.method(token).full_name == symbol and nested[token, "enter"] == count, symbol)
    allocator = core.method("06000965")
    require(allocator.impl == 0x1000 and not allocator.rva and nested["06000965", "service"] == 40 and
            not nested["06000965", "enter"], "wrong string allocator boundary")
    require(nested["06000A44", "enter"] == 10, "Remove(int) did not call Substring(int, int)")


def reject(hosts, out, caller, oracle, images, core):
    # The MethodSpec used for Unsafe.Add<char>(ref char, nint) must not bind
    # to the Int32 overload. A truncated write must never publish storage.
    source = core.method("06000A46").code.hex()
    tail = out / "tail.tsv"
    tail.write_bytes(next(line for line in oracle.read_bytes().splitlines(True) if line.startswith(b"Entry\tTail\t")))
    for name, offset, value, status, count, reason in (
            ("offset", 0x19, 0xc0, 5, 5, "unsupported string slice call edge"),
            ("incomplete", 7, 0x16, 3, 3, "incomplete string construction")):
        image = patch(out, name, images[1], source, offset, value)
        rc, stdout, stderr, files = invoke(hosts, out, caller, [images[0], image], name, tail)
        require(rc == 1 and b"PASS " not in stdout and stderr.count(b"Entry::Tail input=") == count and
                stderr.count(f"actual=-2147483648 status={status}".encode()) == count and
                stderr.count(f"IL_000B: {reason}".encode()) == count, name + " rejection")
        if name == "offset":
            require(all(path.stat().st_size == 0 for path in files), "executed malformed graph")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("StringSlices.cs.in"))
    options = parser.parse_args()
    hosts, out = options.hosts.resolve(), options.out.resolve()
    out.mkdir(parents=True)
    dotnet = Path(shutil.which("dotnet")).resolve()
    runtime = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    check_files(runtime, IMAGES)
    images = [runtime / "System.Runtime.dll", runtime / "System.Private.CoreLib.dll"]
    caller, oracle = prepare(dotnet, options.source, out)
    rc, stdout, stderr, files = invoke(hosts, out, caller, images, "linked", oracle)
    require(rc == 0 and not stderr and b"methods=12 rows=60 exceptions=0" in stdout, "slice differential")
    app, core = Image(caller, digest(caller)), Image(images[1], CORE)
    try:
        check_trace(app, core, files)
        reject(hosts, out, caller, oracle, images, core)
    finally:
        app.close()
        core.close()
    print("String slice IL OK, both hosts, 60 rows, 120 root calls, two negative images")


if __name__ == "__main__":
    main()
