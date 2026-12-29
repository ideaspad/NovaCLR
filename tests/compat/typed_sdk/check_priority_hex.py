"""Run the same CharCases.Ascii fixture with the linked x86 and x64 frameworks.

Supply a linked priority_wasm.py pair and both Windows hosts. The optional
--wasm and --packs arguments exercise an existing Wasm32 archive in Node.
"""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import sys

from check_pair import require
from priority_framework import PINNED, framework_files, verify_framework
from priority_wasm import INPUTS, PRIORITY_STACK, SOURCE, check_copies
from wasm import COMPAT, ROOT, Toolchain, digest, run

sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))
from linked_events import LinkedEvent, LinkedFrame, parse_events


ENTRY = "CharCases::Ascii"
CALLER = "0600034C"
HEX = "System.HexConverter::"
SPAN = "System.ReadOnlySpan`1::"
SITES = (
    ("IL_002F", "0A000951", "IsAsciiHexDigit", "IsHexChar"),
    ("IL_003C", "0A000952", "IsAsciiHexDigitLower", "IsHexLowerChar"),
    ("IL_0049", "0A000953", "IsAsciiHexDigitUpper", "IsHexUpperChar"),
)
# Public Char wrappers and internal HexConverter methods in the pinned images.
TOKENS = {
    "win-x86": (("06000E47", "06002B60"), ("06000E49", "06002B62"), ("06000E48", "06002B61")),
    "win-x64": (("06000E31", "06002B4B"), ("06000E33", "06002B4D"), ("06000E32", "06002B4C")),
}


def units():
    # Chars.cs Input, in INPUTS order. A supplementary scalar visits the
    # span bounds check twice, once for each UTF-16 code unit.
    samples = (
        "\0\t\r \u0085\u00a0\u2028\u2029\u3000",
        "/09:AFGZafgz~\u007f\u0080",
        "éßİıΣςЖ中\u0301\uffff",
        "\ud800A\udfff\U00010400\U0001f680\udbff",
        "\u0669\u00bd\u2165\u00a3\u2014\u2605\U0001d7db",
    )
    for sample in samples:
        data = sample.encode("utf-16-le", errors="surrogatepass")
        for i in range(0, len(data), 2):
            yield int.from_bytes(data[i:i + 2], "little")


def from_char(core, unit):
    def frame(site, token, name, operand=None, children=()):
        row = (ENTRY, core, "06002B5F", site, operand or token, core, token, name)
        return LinkedFrame(row, "return", children)

    table = "06002B63", HEX + "get_CharToHexLookup"
    children = [frame("IL_0001", *table), frame("IL_0009", "06001CF0", SPAN + "get_Length", "0A000273")]
    if unit < 256:
        add = (ENTRY, core, "06001CEF", "IL_0016", "2B0004B4", core, "06008373",
               "System.Runtime.CompilerServices.Unsafe::Add")
        children.append(frame("IL_0010", *table))
        children.append(frame("IL_0019", "06001CEF", SPAN + "get_Item", "0A000275",
                              (LinkedEvent(add, "service"),)))
    convert = (ENTRY, core, "06002B60", "IL_0009", "06002B5F", core, "06002B5F", HEX + "FromChar")
    return LinkedFrame(convert, "return", tuple(children))


def verify_trace(out, arch, image):
    core = PINNED[arch]["System.Private.CoreLib.dll"]
    sites = {site for site, *_ in SITES}
    expected, dispatch = [], []
    for unit in units():
        for (site, raw, public, private), (token, child) in zip(SITES, TOKENS[arch], strict=True):
            name = "System.Char::" + public
            dispatch.extend([(ENTRY, site, "28", raw, ENTRY, CALLER),
                             (name, site, "20000", token, ENTRY, CALLER)])
            root = (ENTRY, image, CALLER, site, raw, core, token, name)
            helper = (ENTRY, core, token, "IL_0001", child, core, child, HEX + private)
            nested = (from_char(core, unit),) if arch == "win-x86" and private == "IsHexChar" else ()
            expected.append(LinkedFrame(root, "return", (LinkedFrame(helper, "return", nested),)))

    def rows(name):
        for line in (out / name).read_text(encoding="utf-8").splitlines():
            yield tuple(line.split("\t"))

    observed = []
    for row in rows("audit.tsv"):
        require(len(row) == 6 and row[4:] == (ENTRY, CALLER), arch + " audit columns")
        if row[1] in sites or "IsAsciiHexDigit" in row[0]:
            observed.append(row)
    require(observed == dispatch, arch + " hex dispatch or original IL return")
    actual = []
    for frame in parse_events(rows("managed.tsv")):
        require(isinstance(frame, LinkedFrame) and frame.row[:3] == (ENTRY, image, CALLER)
                and frame.row[5] == core and frame.outcome == "return", arch + " managed root")
        if frame.row[3] in sites or "IsAsciiHexDigit" in frame.row[7]:
            actual.append(frame)
    require(len(actual) == len(expected), arch + " hex frame count")
    for i, (seen, wanted) in enumerate(zip(actual, expected, strict=True)):
        require(seen == wanted, f"{arch} UTF-16 unit {i // len(SITES)} {wanted.row[7]} subtree")


def invoke(out, label, cmd, dependencies, caller, table, traces=(), env=None):
    load = [arg for file in dependencies for arg in ("--load", file)]
    proc = subprocess.run([*cmd, *load, caller, table, *traces], cwd=out, env=env,
                          capture_output=True, timeout=180)
    (out / (label + ".txt")).write_bytes(proc.stdout)
    (out / (label + ".err")).write_bytes(proc.stderr)
    require(not proc.returncode and not proc.stderr and proc.stdout.splitlines() == [
        b"PASS CharCases::Ascii 5", b"NovaCLR priority methods=1 rows=5 exceptions=0"], str(out / label))


def wasm_client(out, pair, wasm, packs, table):
    out.mkdir()
    tools = Toolchain(packs)
    tools.env.setdefault("EMSDK_PYTHON", str(tools.cxx[0]))
    lib = wasm / "lib/libnovaclr.a"
    require(digest(wasm / "include/novaclr.h") == digest(ROOT / "docs/contracts/novaclr.h"), "Wasm ABI")
    names = framework_files("win-x86", PINNED["win-x86"])
    embed = []
    for file in (pair / "Priority.dll", table, *(pair / name for name in names)):
        shutil.copyfile(file, out / file.name)
        require(digest(out / file.name) == digest(file), file.name)
        embed.extend(["--embed-file", file.name + "@/" + file.name])
    run(out, tools.env, *tools.cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-O1",
        "-I", wasm / "include", "-c", SOURCE / "consumer.c", "-o", "client.o")
    run(out, tools.env, *tools.cxx, "-O1", "-fexceptions", "-sENVIRONMENT=node", *PRIORITY_STACK,
        "-sALLOW_MEMORY_GROWTH", "client.o", lib, *embed, "-o", "client.js")
    invoke(out, "node", [tools.node, "client.js"], [Path(n).name for n in names],
           "Priority.dll", table.name, env=tools.env)
    print("Node Wasm32 win-x86 5/5", digest(lib))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("pair", "plain", "audit", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    parser.add_argument("--wasm", type=Path)
    parser.add_argument("--packs", type=Path)
    args = parser.parse_args()
    require(bool(args.wasm) == bool(args.packs), "supply --wasm and --packs together")
    pair, out = args.pair.resolve(), args.out.resolve()
    caller = pair / "Priority.dll"
    summary = json.loads((COMPAT / "coverage/priority-summary.json").read_text(encoding="utf-8"))
    image = digest(caller)
    require(image == summary["dll_sha256"] and digest(pair / "cases.tsv") == summary["cases_sha256"],
            "Priority caller and reference")
    print("Priority.dll", image, "plain", digest(args.plain), "audit", digest(args.audit))
    check_copies(pair, True)
    verify_framework(pair, {"framework_sha256": PINNED})
    rows = []
    for name in ("cases.tsv", "lf.tsv", "x86.tsv", "x86-lf.tsv"):
        matches = [line for line in (pair / name).read_bytes().splitlines()
                   if line.startswith(b"CharCases\tAscii\t")]
        require(len(matches) == 1 and len(matches[0].split(b"\t")) == 2 + len(INPUTS), name)
        rows.append(matches[0])
    require(len(set(rows)) == 1, "CharCases.Ascii reference parity")
    out.mkdir(parents=True)
    table = out / "ascii.tsv"
    table.write_bytes(rows[0] + b"\n")
    for arch in TOKENS:
        folder = out / arch
        folder.mkdir()
        dependencies = [pair / name for name in framework_files(arch, PINNED[arch])]
        invoke(folder, "plain", [args.plain.resolve()], dependencies, caller, table)
        invoke(folder, "audit", [args.audit.resolve()], dependencies, caller, table,
               ("audit.tsv", "managed.tsv"))
        verify_trace(folder, arch, image)
        print(arch, "plain + audit 5/5, hex traces verified", PINNED[arch]["System.Private.CoreLib.dll"])
    if args.wasm:
        wasm_client(out / "wasm", pair, args.wasm.resolve(), args.packs.resolve(), table)


if __name__ == "__main__":
    main()
